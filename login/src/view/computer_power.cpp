// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "computer_power.hpp"

#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "i18n.hpp"

namespace nexo {

namespace {

constexpr const char *kService = "org.freedesktop.login1", *kPath = "/org/freedesktop/login1", *kManager = "org.freedesktop.login1.Manager";

std::string name_of(std::string_view method) {
  if (method == "Suspend") return _("Sleep");
  if (method == "Reboot") return _("Restart");
  return _("Shut down");
}

}  // namespace

ComputerPower::ComputerPower(bool only_sleep, std::function<void()> changed, std::function<void()> refused)
    : changed_(std::move(changed)), refused_(std::move(refused)) {
  actions_.push_back({"Suspend"});
  if (!only_sleep) {
    actions_.push_back({"Reboot"});
    actions_.push_back({"PowerOff"});
  }
  try {
    bus_ = std::make_unique<nde::DBus>(DBUS_BUS_SYSTEM, [](DBusMessage *) { return false; });
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo: no keys for the power: %s\n", error.what());
    return;
  }
  for (std::size_t i = 0; i < actions_.size(); ++i) ask(i);
}

void ComputerPower::ask(std::size_t action) {
  bus_->call(nde::method_call(kService, kPath, kManager, (std::string("Can") + actions_[action].method).c_str()),
             [this, action](DBusMessage *answer) {
               DBusMessageIter it;
               // "challenge" would need a password, and there is nobody to ask for it.
               actions_[action].allowed = answer && dbus_message_iter_init(answer, &it) && nde::read_string(&it) == "yes";
               changed_();
             });
}

std::vector<PowerKey> ComputerPower::keys() const {
  std::vector<PowerKey> out;
  for (const Action &action : actions_)
    if (action.allowed) out.push_back({name_of(action.method), [this, method = action.method] { act(method); }});
  return out;
}

void ComputerPower::act(const char *method) const {
  nde::Message m = nde::method_call(kService, kPath, kManager, method);
  const dbus_bool_t interactive = FALSE;
  if (!m || !dbus_message_append_args(m.get(), DBUS_TYPE_BOOLEAN, &interactive, DBUS_TYPE_INVALID)) return refused_();
  bus_->call(std::move(m), [this](DBusMessage *answer) {
    if (!answer) refused_();
  });
}

}  // namespace nexo
