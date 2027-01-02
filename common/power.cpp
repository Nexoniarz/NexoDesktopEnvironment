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

// The process ID of nexo-session if it has started us, else 0. It has to be
// our parent, or that of our parent if it says so: the variable alone could be
// about a session that is long gone.
pid_t own_session() {
  const char *text = std::getenv("NEXO_SESSION_PID"), *helper = std::getenv("NEXO_SESSION_HELPER");
  const pid_t parent = getppid();
  if (!text || parent <= 1) return 0;
  if (text == std::to_string(parent)) return parent;
  if (!helper || helper != std::to_string(parent)) return 0;
  const long session = std::strtol(text, nullptr, 10);
  return session > 1 ? static_cast<pid_t>(session) : 0;
}

}  // namespace

Power::Power() {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [](DBusMessage *) { return false; });
  } catch (const std::runtime_error &) {
    // No system bus, so no logind: the menu goes without.
  }
}

namespace {

void append(std::vector<Power::Action> &to, std::vector<Power::Action> more) {
  for (Power::Action &one : more) to.push_back(std::move(one));
}

}  // namespace

std::vector<Power::Action> Power::all() {
  std::vector<Action> out = lock();
  if (bus_) append(out, computer());
  append(out, leave());
  return out;
}

std::vector<Power::Action> Power::session() {
  std::vector<Action> out = lock();
  append(out, leave());
  return out;
}

// Programs lose what isn't saved, so a slip of the hand must not be enough.
void Power::add_to(Menu &menu, const std::vector<Action> &actions) {
  for (const Action &one : actions)
    menu.add(one.name.c_str(), [one] {
      if (one.question.empty() || n_choice("%s", _("Cancel"), one.yes.c_str(), nullptr, one.question.c_str()) == 1) one.press();
    }, first_icon(one.icons, kMenuIcon));
}

std::vector<Power::Action> Power::lock() {
  std::vector<Action> out;
  if (!has_program(kLock)) return out;
  out.push_back({_("Lock"), {"system-lock-screen-symbolic"}, {}, {}, [] {
                   if (launch({kLock}, "") != 0) n_alert("%s", _("The screen can't be locked."));
                 }});
  // Only nexo-login shows a login screen beside this session.
  if (access(kLoginDoor, W_OK) == 0)
    out.push_back({_("Switch user"), {"system-switch-user-symbolic"}, {}, {}, [] {
                     if (launch({kLock, "--switch-user"}, "") != 0) n_alert("%s", _("The screen can't be locked."));
                   }});
  return out;
}

std::vector<Power::Action> Power::leave() {
  if (!own_session() && !(bus_ && std::getenv("XDG_SESSION_ID"))) return {};
  return {{_("Log out"), {"system-log-out-symbolic"}, _("Log out? Programs lose what isn't saved."), _("Log out"), [this] { log_out(); }}};
}

std::vector<Power::Action> Power::computer() {
  return {{_("Sleep"), {"system-suspend-symbolic", "weather-clear-night-symbolic"}, {}, {}, [this] { ask("Suspend"); }},
          {_("Restart"), {"system-reboot-symbolic"}, _("Restart the computer? Programs lose what isn't saved."), _("Restart"), [this] { ask("Reboot"); }},
          {_("Shut down"), {"system-shutdown-symbolic"}, _("Shut down the computer? Programs lose what isn't saved."), _("Shut down"), [this] { ask("PowerOff"); }}};
}

void Power::ask(const char *method) {
  Message m = method_call(kLogin, kLoginPath, kManager, method);
  const dbus_bool_t may_ask = true;  // for a password, if that is needed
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
