// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "service.hpp"

#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "file_view.hpp"
#include "file_work.hpp"
#include "properties.hpp"
#include "shared.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr const char *kName = "org.nexodesktop.Files", *kPath = "/org/nexodesktop/Files";
constexpr const char *kStandard = "org.freedesktop.FileManager1";

std::vector<std::string> read_texts(DBusMessage *message) {
  constexpr std::size_t kMost = 100;  // nobody wants more windows than that
  std::vector<std::string> out;
  DBusMessageIter it, list;
  if (!dbus_message_iter_init(message, &it) || dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY) return out;
  dbus_message_iter_recurse(&it, &list);
  while (dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING && out.size() < kMost) {
    out.push_back(nde::read_string(&list));
    dbus_message_iter_next(&list);
  }
  return out;
}

Item item_of(const fs::path &path, const nde::MimeTypes &types) {
  std::error_code error;
  Item item;
  item.path = path;
  item.name = path.filename().string();
  item.folder = fs::is_directory(path, error);
  item.link = fs::is_symlink(path, error);
  item.type = item.folder ? "inode/directory" : types.type_of(path);
  return item;
}

}  // namespace

Service::Service(Shared &shared) : shared_(shared) {
  try {
    bus_ = std::make_unique<nde::DBus>(DBUS_BUS_SESSION, [this](DBusMessage *message) { return heard(message); });
  } catch (const std::runtime_error &) {
    return;  // then nobody can ask
  }
  // Another file manager may have the names; that is fine.
  bus_->request_name(kName, DBUS_NAME_FLAG_DO_NOT_QUEUE);
  bus_->request_name(kStandard, DBUS_NAME_FLAG_DO_NOT_QUEUE);
}

bool Service::heard(DBusMessage *message) {
  const bool ours = dbus_message_is_method_call(message, kName, "Open");
  const bool folders = dbus_message_is_method_call(message, kStandard, "ShowFolders");
  const bool items = dbus_message_is_method_call(message, kStandard, "ShowItems");
  const bool facts = dbus_message_is_method_call(message, kStandard, "ShowItemProperties");
  if (!ours && !folders && !items && !facts) return false;
  bus_->send(nde::Message(dbus_message_new_method_return(message)));  // first: a question may take long
  std::vector<Place> places;
  std::error_code error;
  for (const std::string &address : read_texts(message)) {
    const auto files = nde::files_from_addresses(address);
    if (files.empty()) {
      if (const auto place = place_at(address); ours && place) places.push_back(*place);
      continue;
    }
    if (!fs::exists(files[0], error)) continue;
    if (facts) show_properties({item_of(files[0], shared_.types)}, shared_.types);
    else if (items || !fs::is_directory(files[0], error)) shared_.open_window({files[0].parent_path()}, files[0]);
    else places.push_back({files[0]});
  }
  if (ours) shared_.open_tabs(places);
  else for (const Place &place : places) shared_.open_window(place);
  return true;
}

bool Service::ask_other(const std::vector<std::string> &addresses) {
  try {
    const nde::DBus bus(DBUS_BUS_SESSION, [](DBusMessage *) { return false; });
    if (!dbus_bus_name_has_owner(bus.get(), kName, nullptr)) return false;
    const nde::Message call = nde::method_call(kName, kPath, kName, "Open");
    if (!call) return false;
    DBusMessageIter it, list;
    dbus_message_iter_init_append(call.get(), &it);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &list);
    for (const std::string &address : addresses) {
      const char *text = address.c_str();
      dbus_message_iter_append_basic(&list, DBUS_TYPE_STRING, &text);
    }
    dbus_message_iter_close_container(&it, &list);
    constexpr int kPatience = 2000;  // milliseconds; then we open a window ourselves
    return nde::Message(dbus_connection_send_with_reply_and_block(bus.get(), call.get(), kPatience, nullptr)) != nullptr;
  } catch (const std::runtime_error &) {
    return false;
  }
}

}  // namespace nexo
