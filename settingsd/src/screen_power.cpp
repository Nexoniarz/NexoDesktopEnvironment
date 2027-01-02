// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "screen_power.hpp"

#include <NTK/Ntk.H>
#include <xcb/dpms.h>

#include <algorithm>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <utility>

namespace nde {

namespace {

constexpr const char *kName = "org.freedesktop.ScreenSaver";
// Programs use either of them.
constexpr const char *kPath = "/org/freedesktop/ScreenSaver", *kOldPath = "/ScreenSaver";
constexpr std::size_t kMostWishes = 1000;  // a broken program must not fill our memory
constexpr double kAgain = 25;              // seconds; shorter than any time that can be set
constexpr std::uint32_t kMinute = 60;

}  // namespace

ScreenPower::ScreenPower() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *there = xcb_get_extension_data(x_.conn(), &xcb_dpms_id);
  if (there && there->present) {
    const Reply<xcb_dpms_capable_reply_t> capable(xcb_dpms_capable_reply(x_.conn(), xcb_dpms_capable(x_.conn()), nullptr));
    has_dpms_ = capable && capable->capable;
  }
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *message) { return handle(message); });
    if (bus_->request_name(kName, DBUS_NAME_FLAG_DO_NOT_QUEUE) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
      std::fputs("nexo-settingsd: another program keeps the screen awake for films\n", stderr);
      bus_.reset();
      return;
    }
    bus_->listen("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg2=''");
    bus_->dispatch();
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-settingsd: %s\n", error.what());
  }
}

ScreenPower::~ScreenPower() {
  Ntk::remove_timeout(on_time, this);
  if (before_ && x_.ok()) write(*before_);
}

ScreenPower::Times ScreenPower::read() const {
  Times out;
  if (has_dpms_) {
    const Reply<xcb_dpms_get_timeouts_reply_t> times(
        xcb_dpms_get_timeouts_reply(x_.conn(), xcb_dpms_get_timeouts(x_.conn()), nullptr));
    const Reply<xcb_dpms_info_reply_t> info(xcb_dpms_info_reply(x_.conn(), xcb_dpms_info(x_.conn()), nullptr));
    if (times && info) {
      out.on = info->state != 0;
      out.standby = times->standby_timeout;
      out.suspend = times->suspend_timeout;
      out.off = times->off_timeout;
    }
  }
  const Reply<xcb_get_screen_saver_reply_t> saver(
      xcb_get_screen_saver_reply(x_.conn(), xcb_get_screen_saver(x_.conn()), nullptr));
  if (saver) {
    out.saver = static_cast<std::int16_t>(saver->timeout);
    out.interval = static_cast<std::int16_t>(saver->interval);
    out.blanking = saver->prefer_blanking;
    out.exposures = saver->allow_exposures;
  }
  return out;
}

void ScreenPower::write(const Times &times) const {
  if (has_dpms_) {
    xcb_dpms_set_timeouts(x_.conn(), times.standby, times.suspend, times.off);
    if (times.on) xcb_dpms_enable(x_.conn());
    else xcb_dpms_disable(x_.conn());
  }
  xcb_set_screen_saver(x_.conn(), times.saver, times.interval, times.blanking, times.exposures);
  xcb_flush(x_.conn());
}

void ScreenPower::set(std::uint32_t minutes) {
  if (!x_.ok()) return;
  if (!before_) before_ = read();
  constexpr std::uint32_t kLongest = std::numeric_limits<std::int16_t>::max();
  const auto seconds = static_cast<std::uint16_t>(std::min(minutes, kLongest / kMinute) * kMinute);
  Times times = *before_;
  times.on = seconds > 0;
  times.standby = times.suspend = times.off = seconds;
  times.saver = static_cast<std::int16_t>(seconds);  // for monitors that can't be turned off
  write(times);
}

void ScreenPower::keep_awake() {
  Ntk::remove_timeout(on_time, this);
  if (wishes_.empty() || !x_.ok()) return;
  // As if somebody had touched the mouse: for the server, the lock, and all who ask how long nobody has.
  xcb_force_screen_saver(x_.conn(), XCB_SCREEN_SAVER_RESET);
  xcb_flush(x_.conn());
  Ntk::add_timeout(kAgain, on_time, this);
}

void ScreenPower::on_time(void *self) { static_cast<ScreenPower *>(self)->keep_awake(); }

bool ScreenPower::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) {
    const char *name = nullptr, *before = nullptr, *now = nullptr;
    if (dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before, DBUS_TYPE_STRING, &now,
                              DBUS_TYPE_INVALID) && *now == '\0') {
      std::erase_if(wishes_, [&](const auto &wish) { return wish.second.program == name; });
      if (wishes_.empty()) keep_awake();
    }
    return true;
  }
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL ||
      !(dbus_message_has_path(message, kPath) || dbus_message_has_path(message, kOldPath)))
    return false;
  const char *sender = dbus_message_get_sender(message);
  const auto refuse = [&](const char *why) {
    bus_->send(Message(dbus_message_new_error(message, DBUS_ERROR_INVALID_ARGS, why)));
    return true;
  };
  if (dbus_message_is_method_call(message, kName, "Inhibit")) {
    const char *program = nullptr, *reason = nullptr;
    if (!sender || !dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &program, DBUS_TYPE_STRING, &reason, DBUS_TYPE_INVALID))
      return refuse("a name and a reason are needed");
    if (wishes_.size() >= kMostWishes) return refuse("there are too many already");
    do ++last_;
    while (last_ == 0 || wishes_.contains(last_));
    wishes_[last_] = {sender};
    keep_awake();
    Message reply(dbus_message_new_method_return(message));
    const dbus_uint32_t number = last_;
    if (reply && dbus_message_append_args(reply.get(), DBUS_TYPE_UINT32, &number, DBUS_TYPE_INVALID)) bus_->send(std::move(reply));
    return true;
  }
  if (dbus_message_is_method_call(message, kName, "UnInhibit")) {
    dbus_uint32_t number = 0;
    if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_UINT32, &number, DBUS_TYPE_INVALID)) return refuse("its number is needed");
    const auto it = wishes_.find(number);
    if (it == wishes_.end() || !sender || it->second.program != sender) return refuse("that isn't one of yours");
    wishes_.erase(it);
    keep_awake();
  } else if (dbus_message_is_method_call(message, kName, "SimulateUserActivity")) {
    if (x_.ok()) {
      xcb_force_screen_saver(x_.conn(), XCB_SCREEN_SAVER_RESET);
      xcb_flush(x_.conn());
    }
  } else {
    return false;
  }
  bus_->send(Message(dbus_message_new_method_return(message)));
  return true;
}

}  // namespace nde
