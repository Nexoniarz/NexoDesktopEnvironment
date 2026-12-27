// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "power.hpp"

#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <cstdlib>
#include <stdexcept>

#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"

namespace nde {

namespace {

constexpr const char *kLogin = "org.freedesktop.login1";
constexpr const char *kLoginPath = "/org/freedesktop/login1";
constexpr const char *kManager = "org.freedesktop.login1.Manager";

// Programs lose what isn't saved, so a slip of the hand must not be enough.
bool confirmed(const char *question, const char *yes) {
  return n_choice("%s", _("Cancel"), yes, nullptr, question) == 1;
}

}  // namespace

Power::Power() {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [](DBusMessage *) { return false; });
  } catch (const std::runtime_error &) {
    // No system bus, so no logind: the menu goes without.
  }
}

void Power::add_to(Menu &menu) {
  if (!bus_) return;
  menu.add(_("Sleep"), [this] { ask("Suspend", true); }, find_icon("system-suspend", kMenuIcon));
  menu.add(_("Restart"), [this] {
    if (confirmed(_("Restart the computer? Programs lose what isn't saved."), _("Restart")))
      ask("Reboot", true);
  }, find_icon("system-reboot", kMenuIcon));
  menu.add(_("Shut down"), [this] {
    if (confirmed(_("Shut down the computer? Programs lose what isn't saved."), _("Shut down")))
      ask("PowerOff", true);
  }, find_icon("system-shutdown", kMenuIcon));
  if (std::getenv("XDG_SESSION_ID"))
    menu.add(_("Log out"), [this] {
      if (confirmed(_("Log out? Programs lose what isn't saved."), _("Log out"))) log_out();
    }, find_icon("system-log-out", kMenuIcon));
}

void Power::ask(const char *method, bool interactive) {
  Message m = method_call(kLogin, kLoginPath, kManager, method);
  const dbus_bool_t may_ask = interactive;  // for a password, if that is needed
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_BOOLEAN, &may_ask, DBUS_TYPE_INVALID);
  bus_->call(std::move(m), [](DBusMessage *answer) {
    // Not from in here: a message has an event loop of its own.
    if (!answer)
      Ntk::add_timeout(0, [](void *) { n_alert("%s", _("The system refused to do that.")); });
  });
}

void Power::log_out() {
  const char *session = std::getenv("XDG_SESSION_ID");
  Message m = method_call(kLogin, kLoginPath, kManager, "TerminateSession");
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &session, DBUS_TYPE_INVALID);
  bus_->send(std::move(m));
}

}  // namespace nde
