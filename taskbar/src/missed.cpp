// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "missed.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "missed_names.hpp"

namespace nde {

namespace {

constexpr std::size_t kMost = 200;  // whatever has that name on the bus

// Not started for a question: without nexo-notify there is nothing to know.
Message question(const char *method) {
  Message m = method_call(kMissedService, kMissedPath, kMissedService, method);
  if (m) dbus_message_set_auto_start(m.get(), 0);
  return m;
}

}  // namespace

MissedNotifications::MissedNotifications(std::function<void()> changed) : changed_(std::move(changed)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;  // none then
  }
  const std::string service = kMissedService;
  bus_->listen("type='signal',sender='" + service + "',interface='" + service + "'");
  bus_->listen("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" + service + "'");
  load();
}

bool MissedNotifications::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, DBUS_INTERFACE_DBUS, "NameOwnerChanged") &&
      dbus_message_has_sender(message, DBUS_SERVICE_DBUS)) {
    seen_.clear();  // another one counts from the start
  } else if (!dbus_message_is_signal(message, kMissedService, "Changed")) {
    return false;
  }
  load();
  return true;
}

void MissedNotifications::load() {
  // Many may come at once: one question at a time, and another if something has changed since.
  if (std::exchange(asking_, true)) {
    ask_again_ = true;
    return;
  }
  bus_->call(question("List"), [this](DBusMessage *answer) {
    asking_ = false;
    read(answer);
    changed_();
    if (std::exchange(ask_again_, false)) load();
  });
}

void MissedNotifications::read(DBusMessage *answer) {
  all_.clear();
  DBusMessageIter it, array;
  const std::string expected = std::string("a") + kMissedEntry;
  if (answer && dbus_message_has_signature(answer, expected.c_str()) && dbus_message_iter_init(answer, &it)) {
    dbus_message_iter_recurse(&it, &array);
    for (; dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_STRUCT && all_.size() < kMost;
         dbus_message_iter_next(&array)) {
      DBusMessageIter entry;
      dbus_message_iter_recurse(&array, &entry);
      Missed m;
      m.id = read_basic<dbus_uint32_t>(&entry, DBUS_TYPE_UINT32).value_or(0);
      for (std::string *text : {&m.app, &m.entry, &m.title, &m.text}) {
        dbus_message_iter_next(&entry);
        *text = read_string(&entry);
      }
      dbus_message_iter_next(&entry);
      m.when = read_basic<dbus_int64_t>(&entry, DBUS_TYPE_INT64).value_or(0);
      dbus_message_iter_next(&entry);
      m.waiting = read_basic<dbus_bool_t>(&entry, DBUS_TYPE_BOOLEAN).value_or(0) != 0;
      all_.push_back(std::move(m));
    }
  }
  std::erase_if(seen_, [this](std::uint32_t id) { return std::ranges::find(all_, id, &Missed::id) == all_.end(); });
}

bool MissedNotifications::has_new() const {
  return std::ranges::any_of(all_, [this](const Missed &m) { return std::ranges::find(seen_, m.id) == seen_.end(); });
}

void MissedNotifications::look_at_all() {
  seen_.clear();
  for (const Missed &m : all_) seen_.push_back(m.id);
}

void MissedNotifications::open(std::uint32_t id, std::uint32_t time, std::function<void()> gone) {
  Message m = question("Open");
  if (!bus_ || !m) return;
  dbus_message_append_args(m.get(), DBUS_TYPE_UINT32, &id, DBUS_TYPE_UINT32, &time, DBUS_TYPE_INVALID);
  bus_->call(std::move(m), [gone = std::move(gone)](DBusMessage *answer) {
    dbus_bool_t shown = 1;
    if (answer && dbus_message_get_args(answer, nullptr, DBUS_TYPE_BOOLEAN, &shown, DBUS_TYPE_INVALID) && !shown) gone();
  });
}

void MissedNotifications::forget(std::uint32_t id) {
  Message m = question("Forget");
  if (!bus_ || !m) return;
  dbus_message_append_args(m.get(), DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
  bus_->send(std::move(m));
}

void MissedNotifications::clear() {
  if (bus_) bus_->send(question("Clear"));
}

}  // namespace nde
