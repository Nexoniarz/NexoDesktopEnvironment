// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pairing.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "objects.hpp"

namespace nde {

namespace {

constexpr const char *kService = "org.bluez";
constexpr const char *kDevice = "org.bluez.Device1";
constexpr const char *kAgent = "org.bluez.Agent1";
constexpr const char *kManager = "org.bluez.AgentManager1";
constexpr const char *kPath = "/org/nexodesktop/BluetoothAgent";
constexpr int kPatience = 120 * 1000;  // milliseconds: people have to look and to type
constexpr dbus_uint32_t kHighestCode = 999999;

Message manager_call(const char *method, const char *more = nullptr) {
  Message m = method_call(kService, "/org/bluez", kManager, method);
  if (!m) return m;
  const char *path = kPath;
  dbus_message_append_args(m.get(), DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
  if (more) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &more, DBUS_TYPE_INVALID);
  return m;
}

// Six digits, as every device shows them.
std::string code_text(dbus_uint32_t code) {
  std::array<char, 16> text{};
  std::snprintf(text.data(), text.size(), "%06u", static_cast<unsigned>(std::min(code, kHighestCode)));
  return text.data();
}

}  // namespace

Pairing::Pairing(std::function<void()> changed) : changed_(std::move(changed)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    // No Bluetooth then.
  }
}

Pairing::~Pairing() {
  if (!device_.empty()) cancel();
}

void Pairing::pair(const std::string &device) {
  if (!bus_ || !device_.empty()) return;
  device_ = device;
  failed_.clear();
  // Only for this device and time: afterwards nobody can pair unasked.
  bus_->call(manager_call("RegisterAgent", "KeyboardDisplay"), [this, device](DBusMessage *) {
    if (device != device_) return;
    bus_->call(method_call(kService, device, kDevice, "Pair"),
               [this, device](DBusMessage *answer) { finish(device, answer != nullptr); }, kPatience);
  });
  changed_();
}

void Pairing::finish(const std::string &device, bool worked) {
  if (device != device_) return;  // cancelled
  device_.clear();
  question_.reset();
  asks_ = Asks::Nothing;
  bus_->send(manager_call("UnregisterAgent"));
  if (worked) {
    // So that it may connect by itself from now on, as a mouse does.
    bus_->send(set_property(kService, device, kDevice, "Trusted", true));
    bus_->call(method_call(kService, device, kDevice, "Connect"), [](DBusMessage *) {});
  } else {
    failed_ = device;
  }
  changed_();
}

void Pairing::cancel() {
  if (!bus_ || device_.empty()) return;
  refuse();
  bus_->send(method_call(kService, device_, kDevice, "CancelPairing"));
  bus_->send(manager_call("UnregisterAgent"));
  device_.clear();
  asks_ = Asks::Nothing;
}

void Pairing::refuse() {
  if (!question_) return;
  bus_->send(Message(dbus_message_new_error(question_.get(), "org.bluez.Error.Rejected", "Refused by the user")));
  question_.reset();
}

void Pairing::ask(DBusMessage *message, Asks what, std::string code) {
  refuse();  // an older one that BlueZ no longer needs
  asks_ = what;
  code_ = std::move(code);
  question_.reset(dbus_message_ref(message));
  changed_();
}

void Pairing::agree() {
  if (!question_ || asks_ != Asks::Same) return;
  bus_->send(Message(dbus_message_new_method_return(question_.get())));
  question_.reset();
  asks_ = Asks::Nothing;
  changed_();
}

void Pairing::answer(const std::string &code) {
  if (!question_ || asks_ != Asks::Code) return;
  Message m(dbus_message_new_method_return(question_.get()));
  if (!m) return;
  if (wants_number_) {
    dbus_uint32_t number = 0;
    const auto [end, error] = std::from_chars(code.data(), code.data() + code.size(), number);
    if (error != std::errc() || end != code.data() + code.size() || number > kHighestCode) return;
    dbus_message_append_args(m.get(), DBUS_TYPE_UINT32, &number, DBUS_TYPE_INVALID);
  } else {
    constexpr std::size_t kLongest = 16;  // of a PIN
    if (code.empty() || code.size() > kLongest || !dbus_validate_utf8(code.c_str(), nullptr)) return;
    const char *text = code.c_str();
    dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
  }
  bus_->send(std::move(m));
  question_.reset();
  asks_ = Asks::Nothing;
  changed_();
}

bool Pairing::handle(DBusMessage *message) {
  const char *interface = dbus_message_get_interface(message), *member = dbus_message_get_member(message);
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL || !interface || !member ||
      std::string_view(interface) != kAgent || !dbus_message_has_path(message, kPath))
    return false;
  const std::string_view what = member;
  const auto reply = [&] { bus_->send(Message(dbus_message_new_method_return(message))); };
  if (what == "Release" || what == "Cancel") {
    question_.reset();
    asks_ = Asks::Nothing;
    reply();
    changed_();
    return true;
  }
  // The rest is about a device, and only the one the user has chosen.
  DBusMessageIter it;
  if (!dbus_message_iter_init(message, &it) || device_.empty() || read_string(&it) != device_) {
    bus_->send(Message(dbus_message_new_error(message, "org.bluez.Error.Rejected", "Nobody has asked for this device")));
    return true;
  }
  const bool more = dbus_message_iter_next(&it);
  const auto number = more ? read_basic<dbus_uint32_t>(&it, DBUS_TYPE_UINT32) : std::nullopt;
  if (what == "RequestConfirmation" && number) {
    ask(message, Asks::Same, code_text(*number));
  } else if (what == "DisplayPasskey" || what == "DisplayPinCode") {
    reply();
    question_.reset();
    asks_ = Asks::Type;
    code_ = number ? code_text(*number) : more ? read_string(&it) : std::string();
    changed_();
  } else if (what == "RequestPinCode" || what == "RequestPasskey") {
    wants_number_ = what == "RequestPasskey";
    ask(message, Asks::Code, {});
  } else {
    reply();  // RequestAuthorization, AuthorizeService: the user has just chosen this device
  }
  return true;
}

}  // namespace nde
