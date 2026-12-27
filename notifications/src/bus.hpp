// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// org.freedesktop.Notifications on the session bus: the interface every
// program uses to send notifications (Desktop Notifications Specification 1.2).
#pragma once

#include <dbus/dbus.h>

#include <functional>
#include <string>

#include "notification.hpp"

namespace nde {

class Bus {
 public:
  struct Handlers {
    // A new notification, or a new text for the one with the ID `replaces`.
    // Returns its ID.
    std::function<std::uint32_t(Notification, std::uint32_t replaces)> notify;
    std::function<bool(std::uint32_t)> close;  // false: there is none with this ID
    std::function<void()> lost;                // the bus is gone, or another daemon took over
  };

  // Throws std::runtime_error without a bus, or when another daemon runs and
  // `replace` is false.
  Bus(Handlers handlers, bool replace);
  ~Bus();
  Bus(const Bus &) = delete;
  Bus &operator=(const Bus &) = delete;

  void send_closed(std::uint32_t id, CloseReason reason);
  void send_action(std::uint32_t id, const std::string &key);
  // Goes before send_action(): lets the program take the focus.
  void send_token(std::uint32_t id, const std::string &token);

 private:
  static DBusHandlerResult on_message(DBusConnection *, DBusMessage *, void *self);
  static void on_readable(int fd, void *self);
  DBusHandlerResult handle(DBusMessage *message);
  void handle_notify(DBusMessage *message);
  void reply(DBusMessage *message);
  void reply_error(DBusMessage *to, const char *name, const char *text);
  void send_id_text(const char *signal, std::uint32_t id, const std::string &text);
  std::uint32_t pid_of(const char *sender);

  DBusConnection *conn_ = nullptr;
  int fd_ = -1;
  Handlers handlers_;
};

}  // namespace nde
