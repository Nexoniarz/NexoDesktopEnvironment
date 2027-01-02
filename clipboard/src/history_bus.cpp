// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "history_bus.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "history_names.hpp"
#include "text.hpp"

namespace nde {

HistoryBus::HistoryBus(const History &history, Handlers handlers)
    : history_(history), handlers_(std::move(handlers)), bus_(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); }) {
  if (bus_.request_name(kHistoryService, DBUS_NAME_FLAG_DO_NOT_QUEUE) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    std::fprintf(stderr, "nexo-clipboard: %s is taken, so the history can't be shown\n", kHistoryService);
  bus_.dispatch();  // what came in while we asked for the name
}

bool HistoryBus::handle(DBusMessage *m) {
  if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL || !dbus_message_has_path(m, kHistoryPath)) return false;
  dbus_uint32_t id = 0, time = 0;
  const auto asks = [m](const char *method, const char *signature) {
    return dbus_message_is_method_call(m, kHistoryService, method) && dbus_message_has_signature(m, signature);
  };
  const bool with_id = dbus_message_has_signature(m, "u") && dbus_message_get_args(m, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
  if (asks("List", "")) {
    bus_.send(list(m));
    return true;
  }
  if (with_id && asks("Picture", "u")) {
    bus_.send(picture(m, id));
    return true;
  }
  const bool locations = asks("ChooseLocations", "uu");
  if ((locations || asks("Choose", "uu")) &&
      dbus_message_get_args(m, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_UINT32, &time, DBUS_TYPE_INVALID)) {
    const dbus_bool_t done = (locations ? handlers_.choose_locations(id, time) : handlers_.choose(id, time)) ? 1 : 0;
    Message answer(dbus_message_new_method_return(m));
    if (answer) dbus_message_append_args(answer.get(), DBUS_TYPE_BOOLEAN, &done, DBUS_TYPE_INVALID);
    bus_.send(std::move(answer));
    return true;
  }
  if (with_id && asks("Forget", "u")) handlers_.forget(id);
  else if (asks("Clear", "")) handlers_.clear();
  else return false;  // libdbus answers with an error
  bus_.send(Message(dbus_message_new_method_return(m)));
  return true;
}

Message HistoryBus::list(DBusMessage *question) const {
  Message answer(dbus_message_new_method_return(question));
  if (!answer) return answer;
  const auto now = History::Clock::now();
  DBusMessageIter it, array;
  dbus_message_iter_init_append(answer.get(), &it);
  if (!dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, kHistoryEntry, &array)) return nullptr;
  for (const Copy &copy : history_.all()) {
    DBusMessageIter entry;
    if (!dbus_message_iter_open_container(&array, DBUS_TYPE_STRUCT, nullptr, &entry)) {
      dbus_message_iter_abandon_container(&it, &array);
      return nullptr;
    }
    const dbus_uint32_t id = copy.id;
    const char *kind = copy.kind == CopyKind::Text ? kKindText : copy.kind == CopyKind::Files ? kKindFiles : kKindPicture;
    const dbus_int64_t ago = std::chrono::duration_cast<std::chrono::seconds>(now - copy.when).count();
    std::string text;  // libdbus ends the process over what isn't UTF-8; lines stay lines
    for (std::size_t at = 0; at <= copy.text.size();) {
      const std::size_t end = std::min(copy.text.find('\n', at), copy.text.size());
      if (at > 0) text += '\n';
      std::string line = copy.text.substr(at, end - at);
      if (line.ends_with('\r')) line.pop_back();
      std::ranges::replace(line, '\t', ' ');
      text += printable(line);
      at = end + 1;
    }
    const char *bytes = text.c_str();
    const bool ok = dbus_message_iter_append_basic(&entry, DBUS_TYPE_UINT32, &id) && dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &kind) &&
                    dbus_message_iter_append_basic(&entry, DBUS_TYPE_INT64, &ago) && dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &bytes);
    if (!ok || !dbus_message_iter_close_container(&array, &entry)) {
      if (!ok) dbus_message_iter_abandon_container(&array, &entry);
      dbus_message_iter_abandon_container(&it, &array);
      return nullptr;  // no memory; the asker's time runs out
    }
  }
  return dbus_message_iter_close_container(&it, &array) ? std::move(answer) : nullptr;
}

Message HistoryBus::picture(DBusMessage *question, std::uint32_t id) const {
  Message answer(dbus_message_new_method_return(question));
  if (!answer) return answer;
  const Copy *copy = history_.find(id);
  const Item *item = copy ? copy->item(history_.targets().picture) : nullptr;
  const std::uint8_t *bytes = item ? item->bytes.data() : nullptr;
  const int length = item ? static_cast<int>(item->bytes.size()) : 0;  // at most History::kLargest
  dbus_message_append_args(answer.get(), DBUS_TYPE_ARRAY, DBUS_TYPE_BYTE, &bytes, length, DBUS_TYPE_INVALID);
  return answer;
}

void HistoryBus::send_changed() { bus_.send(Message(dbus_message_new_signal(kHistoryPath, kHistoryService, "Changed"))); }

}  // namespace nde
