// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A connection to D-Bus that lives in the toolkit's event loop.
#pragma once

#include <dbus/dbus.h>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace nde {

struct UnrefMessage {
  void operator()(DBusMessage *m) const noexcept { dbus_message_unref(m); }
};
using Message = std::unique_ptr<DBusMessage, UnrefMessage>;

// Values of another type than expected come back empty: they are from other programs.
std::string read_string(DBusMessageIter *it);  // also object paths

template <typename T>
std::optional<T> read_basic(DBusMessageIter *it, int type) {
  if (dbus_message_iter_get_arg_type(it) != type) return std::nullopt;
  T value{};
  dbus_message_iter_get_basic(it, &value);
  return value;
}

// Calls `each` with the key and the value inside its variant, for a{sv}.
void read_dict(DBusMessageIter *array,
               const std::function<void(const std::string &, DBusMessageIter *)> &each);

class DBus {
 public:
  static constexpr int kAnswerMs = 5000;

  // Gets messages to us and signals we asked for; true if it was one it knows.
  using Handler = std::function<bool(DBusMessage *)>;

  // Throws std::runtime_error if there is no such bus.
  DBus(DBusBusType bus, Handler handler);
  ~DBus();
  DBus(const DBus &) = delete;
  DBus &operator=(const DBus &) = delete;

  DBusConnection *get() const { return conn_; }
  // The flags and results of dbus_bus_request_name(); -1 on errors.
  int request_name(const char *name, unsigned flags);
  void listen(const std::string &match);
  void send(Message message);
  // Doesn't wait. `done` gets the answer, or nullptr for an error or a program
  // that doesn't answer; not at all once this object is gone.
  // A few seconds are enough, unless people have to do something first.
  void call(Message message, std::function<void(DBusMessage *)> done, int milliseconds = kAnswerMs);
  void dispatch();

 private:
  static DBusHandlerResult on_message(DBusConnection *, DBusMessage *message, void *self);
  static void on_readable(int fd, void *self);
  static void on_timeout(void *timeout);
  static dbus_bool_t add_timeout(DBusTimeout *timeout, void *);
  static void remove_timeout(DBusTimeout *timeout, void *);

  struct Answer {
    Message message;  // nullptr for an error
    std::function<void(DBusMessage *)> done;
  };

  DBusConnection *conn_ = nullptr;
  int fd_ = -1;
  Handler handler_;
  std::deque<Answer> answers_;  // that have come and are not handled yet
  bool dispatching_ = false;    // libdbus is at it
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

// Whether the bus takes it as the name of a program or an object. libdbus
// ends the process over a wrong one.
bool valid_target(const std::string &service, const std::string &path);

// nullptr if the target is wrong.
Message method_call(const std::string &service, const std::string &path,
                    const char *interface, const char *method);

}  // namespace nde
