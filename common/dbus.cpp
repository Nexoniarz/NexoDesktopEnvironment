// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "dbus.hpp"

#include <NTK/Ntk.H>

#include <stdexcept>
#include <utility>

namespace nde {

std::string read_string(DBusMessageIter *it) {
  const int type = dbus_message_iter_get_arg_type(it);
  if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) return {};
  const char *text = "";
  dbus_message_iter_get_basic(it, &text);
  return text;
}

void read_dict(DBusMessageIter *array,
               const std::function<void(const std::string &, DBusMessageIter *)> &each) {
  if (dbus_message_iter_get_arg_type(array) != DBUS_TYPE_ARRAY) return;
  DBusMessageIter dict;
  for (dbus_message_iter_recurse(array, &dict);
       dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY;
       dbus_message_iter_next(&dict)) {
    DBusMessageIter entry, value;
    dbus_message_iter_recurse(&dict, &entry);
    const std::string key = read_string(&entry);
    dbus_message_iter_next(&entry);
    if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_VARIANT) continue;
    dbus_message_iter_recurse(&entry, &value);
    each(key, &value);
  }
}

bool valid_target(const std::string &service, const std::string &path) {
  return dbus_validate_bus_name(service.c_str(), nullptr) &&
         dbus_validate_path(path.c_str(), nullptr);
}

Message method_call(const std::string &service, const std::string &path, const char *interface,
                    const char *method) {
  if (!valid_target(service, path)) return nullptr;
  return Message(
      dbus_message_new_method_call(service.c_str(), path.c_str(), interface, method));
}

DBus::DBus(DBusBusType bus, Handler handler) : handler_(std::move(handler)) {
  DBusError error;
  dbus_error_init(&error);
  conn_ = dbus_bus_get_private(bus, &error);
  if (!conn_) {
    const std::string text = error.message ? error.message : "unknown error";
    dbus_error_free(&error);
    throw std::runtime_error("no connection to D-Bus: " + text);
  }
  dbus_connection_set_exit_on_disconnect(conn_, FALSE);
  if (!dbus_connection_add_filter(conn_, on_message, this, nullptr) ||
      !dbus_connection_set_timeout_functions(conn_, add_timeout, remove_timeout, nullptr, nullptr,
                                             nullptr) ||
      !dbus_connection_get_unix_fd(conn_, &fd_)) {
    dbus_connection_close(conn_);
    dbus_connection_unref(conn_);
    throw std::runtime_error("no connection to D-Bus");
  }
  Ntk::add_fd(fd_, NTK_READ, on_readable, this);
}

DBus::~DBus() {
  alive_.reset();
  Ntk::remove_fd(fd_);
  dbus_connection_remove_filter(conn_, on_message, this);
  dbus_connection_flush(conn_);
  dbus_connection_close(conn_);
  dbus_connection_unref(conn_);
}

int DBus::request_name(const char *name, unsigned flags) {
  return dbus_bus_request_name(conn_, name, flags, nullptr);
}

void DBus::listen(const std::string &match) {
  dbus_bus_add_match(conn_, match.c_str(), nullptr);  // without an error it doesn't wait
}

void DBus::send(Message message) {
  if (!message) return;
  dbus_connection_send(conn_, message.get(), nullptr);
  dbus_connection_flush(conn_);
}

void DBus::call(Message message, std::function<void(DBusMessage *)> done, int milliseconds) {
  if (!message) return done(nullptr);
  DBusPendingCall *pending = nullptr;
  if (!dbus_connection_send_with_reply(conn_, message.get(), &pending, milliseconds) || !pending)
    return done(nullptr);
  struct Waiting {
    DBus *bus;
    std::weak_ptr<bool> alive;
    std::function<void(DBusMessage *)> done;
  };
  const auto on_answer = [](DBusPendingCall *call, void *data) {
    auto *waiting = static_cast<Waiting *>(data);
    Message answer(dbus_pending_call_steal_reply(call));
    if (waiting->alive.expired()) return;
    const bool ok = answer && dbus_message_get_type(answer.get()) != DBUS_MESSAGE_TYPE_ERROR;
    waiting->bus->answers_.push_back({ok ? std::move(answer) : nullptr, std::move(waiting->done)});
  };
  auto *waiting = new Waiting{this, alive_, std::move(done)};  // freed with the pending call
  if (!dbus_pending_call_set_notify(pending, on_answer, waiting,
                                    [](void *data) { delete static_cast<Waiting *>(data); }))
    delete waiting;
  dbus_pending_call_unref(pending);  // libdbus keeps it until the answer
  dbus_connection_flush(conn_);
}

// A question to the user has an event loop of its own, which comes here again.
// libdbus would then wait for itself forever, so answers are handled outside of
// it, each before the next message: they stay in order with the signals.
void DBus::dispatch() {
  if (dispatching_) return;  // in the event loop of a handler; what is there waits for its end
  const std::weak_ptr<bool> alive = alive_;
  bool more = true;
  while (more) {
    dispatching_ = true;
    more = dbus_connection_dispatch(conn_) == DBUS_DISPATCH_DATA_REMAINS;
    if (alive.expired()) return;
    dispatching_ = false;
    while (!answers_.empty()) {
      const Answer answer = std::move(answers_.front());
      answers_.pop_front();
      answer.done(answer.message.get());
      if (alive.expired()) return;
    }
  }
}

void DBus::on_readable(int, void *data) {
  auto *self = static_cast<DBus *>(data);
  dbus_connection_read_write(self->conn_, 0);
  self->dispatch();
}

DBusHandlerResult DBus::on_message(DBusConnection *, DBusMessage *message, void *self) {
  return static_cast<DBus *>(self)->handler_(message) ? DBUS_HANDLER_RESULT_HANDLED
                                                      : DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

dbus_bool_t DBus::add_timeout(DBusTimeout *timeout, void *) {
  if (dbus_timeout_get_enabled(timeout))
    Ntk::add_timeout(dbus_timeout_get_interval(timeout) / 1000.0, on_timeout, timeout);
  return TRUE;
}

void DBus::remove_timeout(DBusTimeout *timeout, void *) { Ntk::remove_timeout(on_timeout, timeout); }

void DBus::on_timeout(void *data) {
  auto *timeout = static_cast<DBusTimeout *>(data);
  // Again before handling it, which may remove it. The answer it makes is
  // dispatched when the event loop comes round, at the latest with that.
  Ntk::repeat_timeout(dbus_timeout_get_interval(timeout) / 1000.0, on_timeout, timeout);
  dbus_timeout_handle(timeout);
}

}  // namespace nde
