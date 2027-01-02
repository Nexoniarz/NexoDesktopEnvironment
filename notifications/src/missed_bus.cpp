// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "missed_bus.hpp"

#include <cstdio>
#include <utility>

#include "missed_names.hpp"

namespace nde {

MissedBus::MissedBus(Handlers handlers)
    : handlers_(std::move(handlers)), bus_(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); }) {
  constexpr unsigned kFlags =
      DBUS_NAME_FLAG_ALLOW_REPLACEMENT | DBUS_NAME_FLAG_DO_NOT_QUEUE | DBUS_NAME_FLAG_REPLACE_EXISTING;
  if (bus_.request_name(kMissedService, kFlags) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    std::fprintf(stderr, "nexo-notify: %s is taken, so missed notifications aren't listed\n", kMissedService);
  bus_.dispatch();  // what came in while we asked for the name
}

bool MissedBus::handle(DBusMessage *m) {
  if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL || !dbus_message_has_path(m, kMissedPath)) return false;
  dbus_uint32_t id = 0, time = 0;
  if (dbus_message_is_method_call(m, kMissedService, "List")) {
    send_list(m);
    return true;
  }
  if (dbus_message_is_method_call(m, kMissedService, "Open") && dbus_message_has_signature(m, "uu") &&
      dbus_message_get_args(m, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_UINT32, &time, DBUS_TYPE_INVALID)) {
    const dbus_bool_t shown = handlers_.open(id, time) ? 1 : 0;
    Message answer(dbus_message_new_method_return(m));
    if (answer) dbus_message_append_args(answer.get(), DBUS_TYPE_BOOLEAN, &shown, DBUS_TYPE_INVALID);
    bus_.send(std::move(answer));
    return true;
  }
  if (dbus_message_is_method_call(m, kMissedService, "Forget") && dbus_message_has_signature(m, "u") &&
      dbus_message_get_args(m, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID)) {
    handlers_.forget(id);
  } else if (dbus_message_is_method_call(m, kMissedService, "Clear")) {
    handlers_.clear();
  } else {
    return false;  // libdbus answers with an error
  }
  bus_.send(Message(dbus_message_new_method_return(m)));
  return true;
}

void MissedBus::send_list(DBusMessage *question) {
  Message answer(dbus_message_new_method_return(question));
  if (!answer) return;
  DBusMessageIter it, array;
  dbus_message_iter_init_append(answer.get(), &it);
  bool ok = dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, kMissedEntry, &array) != 0;
  if (!ok) return;
  for (const auto &[n, waiting] : handlers_.list()) {
    DBusMessageIter entry;
    if (!dbus_message_iter_open_container(&array, DBUS_TYPE_STRUCT, nullptr, &entry)) {
      ok = false;
      break;
    }
    const dbus_uint32_t id = n->id;
    const dbus_int64_t when = n->when;
    const dbus_bool_t waits = waiting ? 1 : 0;
    ok = dbus_message_iter_append_basic(&entry, DBUS_TYPE_UINT32, &id) != 0;
    for (const std::string *text : {&n->app_name, &n->desktop_entry, &n->title, &n->body}) {
      const char *bytes = text->c_str();
      ok = ok && dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &bytes);
    }
    ok = ok && dbus_message_iter_append_basic(&entry, DBUS_TYPE_INT64, &when) &&
         dbus_message_iter_append_basic(&entry, DBUS_TYPE_BOOLEAN, &waits);
    if (!ok) {
      dbus_message_iter_abandon_container(&array, &entry);
      break;
    }
    ok = dbus_message_iter_close_container(&array, &entry) != 0;
  }
  if (!ok) return dbus_message_iter_abandon_container(&it, &array);  // no memory; the asker's time runs out
  if (dbus_message_iter_close_container(&it, &array)) bus_.send(std::move(answer));
}

void MissedBus::send_changed() {
  bus_.send(Message(dbus_message_new_signal(kMissedPath, kMissedService, "Changed")));
}

}  // namespace nde
