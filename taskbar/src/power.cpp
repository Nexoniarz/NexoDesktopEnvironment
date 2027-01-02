// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "power.hpp"

#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <signal.h>
#include <unistd.h>

#include <cstdlib>
#include <stdexcept>
#include <string>

#include "apps.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "login_door.hpp"
#include "menus.hpp"

namespace nde {

namespace {

constexpr const char *kLock = "nexo-lock";  // of the login manager
constexpr const char *kLogin = "org.freedesktop.login1";
constexpr const char *kLoginPath = "/org/freedesktop/login1";
constexpr const char *kManager = "org.freedesktop.login1.Manager";

// Programs lose what isn't saved, so a slip of the hand must not be enough.
bool confirmed(const char *question, const char *yes) {
  return n_choice("%s", _("Cancel"), yes, nullptr, question) == 1;
}

// The process ID of nexo-session if it has started us, else 0. It has to be
// our parent: the variable alone could be about a session that is long gone.
pid_t own_session() {
  const char *text = std::getenv("NEXO_SESSION_PID");
  const pid_t parent = getppid();
  return text && parent > 1 && text == std::to_string(parent) ? parent : 0;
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
  add_lock(menu);
  if (bus_) add_computer(menu);
  add_log_out(menu);
}

void Power::add_session(Menu &menu) {
  add_lock(menu);
  add_log_out(menu);
}

void Power::add_lock(Menu &menu) {
  if (has_program(kLock))
    menu.add(_("Lock"), [] {
      if (launch({kLock}, "") != 0) n_alert("%s", _("The screen can't be locked."));
    }, first_icon({"system-lock-screen-symbolic"}, kMenuIcon));
  // Only nexo-login shows a login screen beside this session.
  if (has_program(kLock) && access(kLoginDoor, W_OK) == 0)
    menu.add(_("Switch user"), [] {
      if (launch({kLock, "--switch-user"}, "") != 0) n_alert("%s", _("The screen can't be locked."));
    }, first_icon({"system-switch-user-symbolic"}, kMenuIcon));
}

void Power::add_log_out(Menu &menu) {
  if (own_session() || (bus_ && std::getenv("XDG_SESSION_ID")))
    menu.add(_("Log out"), [this] {
      if (confirmed(_("Log out? Programs lose what isn't saved."), _("Log out"))) log_out();
    }, first_icon({"system-log-out-symbolic"}, kMenuIcon));
}

void Power::add_computer(Menu &menu) {
  menu.add(_("Sleep"), [this] { ask("Suspend", true); }, first_icon({"system-suspend-symbolic", "weather-clear-night-symbolic"}, kMenuIcon));
  menu.add(_("Restart"), [this] {
    if (confirmed(_("Restart the computer? Programs lose what isn't saved."), _("Restart")))
      ask("Reboot", true);
  }, first_icon({"system-reboot-symbolic"}, kMenuIcon));
  menu.add(_("Shut down"), [this] {
    if (confirmed(_("Shut down the computer? Programs lose what isn't saved."), _("Shut down")))
      ask("PowerOff", true);
  }, first_icon({"system-shutdown-symbolic"}, kMenuIcon));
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
  if (const pid_t session_program = own_session()) {
    kill(session_program, SIGTERM);  // it ends us and the others in order
    return;
  }
  const char *session = std::getenv("XDG_SESSION_ID");
  Message m = method_call(kLogin, kLoginPath, kManager, "TerminateSession");
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &session, DBUS_TYPE_INVALID);
  bus_->send(std::move(m));
}

}  // namespace nde
