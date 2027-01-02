// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "portal.hpp"

#include <NTK/N_Relief.H>

#include <array>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "apps.hpp"

namespace nde {

namespace {

constexpr const char *kName = "org.freedesktop.impl.portal.desktop.nde";
constexpr const char *kPath = "/org/freedesktop/portal/desktop";
constexpr const char *kSettings = "org.freedesktop.impl.portal.Settings";
constexpr const char *kFiles = "org.freedesktop.impl.portal.FileChooser";
constexpr const char *kRequest = "org.freedesktop.impl.portal.Request";
constexpr const char *kAppearance = "org.freedesktop.appearance";
constexpr std::array<const char *, 2> kKeys{"color-scheme", "accent-color"};
constexpr std::size_t kMostDialogs = 16;

// "org.example.*" is everything below it, and nothing at all is everything.
bool wanted(const std::vector<std::string> &names, std::string_view name) {
  if (names.empty()) return true;
  for (const std::string &each : names) {
    if (each.empty() || each == name) return true;
    if (each.ends_with('*') && name.starts_with(std::string_view(each).substr(0, each.size() - 1))) return true;
  }
  return false;
}

}  // namespace

Portal::Portal(std::function<void()> lost) : lost_(std::move(lost)) {
  types_.load(data_folders());
  bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); });
  settings_ = std::make_unique<SettingsClient>([this] { look_changed(); });
  shown_ = now(*settings_);
  if (bus_->request_name(kName, DBUS_NAME_FLAG_DO_NOT_QUEUE) != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    throw std::runtime_error("another one is running already");
  bus_->dispatch();
}

Portal::Shown Portal::now(const SettingsClient &settings) {
  constexpr std::uint32_t kNoWish = 0, kDark = 1, kLight = 2;
  constexpr unsigned kRgb = 0xFFFFFF, kIndexBits = 8;  // NTK has a colour's index in the lowest byte
  if (!settings.available()) return {kNoWish, 0};
  return {settings.text(kTheme) == "light" ? kLight : kDark,
          static_cast<unsigned>(N_Relief::rgb(RELIEF_ACCENT)) >> kIndexBits & kRgb};
}

void Portal::look_changed() {
  if (!settings_) return;  // still being made
  const Shown before = std::exchange(shown_, now(*settings_));
  if (before.scheme != shown_.scheme) tell(kKeys[0]);
  if (before.accent != shown_.accent) tell(kKeys[1]);
}

void Portal::tell(const char *key) {
  Message signal(dbus_message_new_signal(kPath, kSettings, "SettingChanged"));
  if (!signal) return;
  DBusMessageIter it;
  dbus_message_iter_init_append(signal.get(), &it);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &kAppearance);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &key);
  append_value(&it, key);
  bus_->send(std::move(signal));
}

void Portal::append_value(DBusMessageIter *to, const std::string &key) const {
  DBusMessageIter variant, parts;
  if (key == kKeys[0]) {
    const dbus_uint32_t scheme = shown_.scheme;
    dbus_message_iter_open_container(to, DBUS_TYPE_VARIANT, "u", &variant);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &scheme);
  } else {
    constexpr double kMost = 255.0;
    dbus_message_iter_open_container(to, DBUS_TYPE_VARIANT, "(ddd)", &variant);
    dbus_message_iter_open_container(&variant, DBUS_TYPE_STRUCT, nullptr, &parts);
    for (const unsigned shift : {16U, 8U, 0U}) {
      // Out of range means that there is none.
      const double part = shown_.scheme == 0 ? -1.0 : (shown_.accent >> shift & 0xFFU) / kMost;
      dbus_message_iter_append_basic(&parts, DBUS_TYPE_DOUBLE, &part);
    }
    dbus_message_iter_close_container(&variant, &parts);
  }
  dbus_message_iter_close_container(to, &variant);
}

bool Portal::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, DBUS_INTERFACE_LOCAL, "Disconnected")) {
    lost_();
    return true;
  }
  if (dbus_message_is_method_call(message, kRequest, "Close")) {
    const char *path = dbus_message_get_path(message);
    for (const auto &dialog : dialogs_)
      if (path && dialog->handle() == path) dialog->close();
    bus_->send(Message(dbus_message_new_method_return(message)));
    return true;
  }
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL || !dbus_message_has_path(message, kPath)) return false;
  if (dbus_message_is_method_call(message, kSettings, "Read")) read(message);
  else if (dbus_message_is_method_call(message, kSettings, "ReadAll")) read_all(message);
  else if (dbus_message_is_method_call(message, kFiles, "OpenFile")) open(message, Request::Kind::Open);
  else if (dbus_message_is_method_call(message, kFiles, "SaveFile")) open(message, Request::Kind::Save);
  else if (dbus_message_is_method_call(message, kFiles, "SaveFiles")) open(message, Request::Kind::SaveSeveral);
  else if (dbus_message_is_method_call(message, DBUS_INTERFACE_PROPERTIES, "Get") ||
           dbus_message_is_method_call(message, DBUS_INTERFACE_PROPERTIES, "GetAll")) version(message);
  else return false;
  return true;
}

void Portal::error(DBusMessage *to, const char *name, const char *text) { bus_->send(Message(dbus_message_new_error(to, name, text))); }

void Portal::read(DBusMessage *message) {
  const char *space = nullptr, *key = nullptr;
  if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &space, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID))
    return error(message, DBUS_ERROR_INVALID_ARGS, "a namespace and a key are needed");
  if (std::string_view(space) != kAppearance || (std::string_view(key) != kKeys[0] && std::string_view(key) != kKeys[1]))
    return error(message, "org.freedesktop.portal.Error.NotFound", "there is no such setting");
  Message answer(dbus_message_new_method_return(message));
  if (!answer) return;
  DBusMessageIter it;
  dbus_message_iter_init_append(answer.get(), &it);
  append_value(&it, key);
  bus_->send(std::move(answer));
}

void Portal::read_all(DBusMessage *message) {
  constexpr std::size_t kMostNames = 100;
  std::vector<std::string> names;
  DBusMessageIter it, list;
  if (!dbus_message_has_signature(message, "as") || !dbus_message_iter_init(message, &it))
    return error(message, DBUS_ERROR_INVALID_ARGS, "a list of namespaces is needed");
  for (dbus_message_iter_recurse(&it, &list);
       dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING && names.size() < kMostNames; dbus_message_iter_next(&list))
    names.push_back(read_string(&list));
  Message answer(dbus_message_new_method_return(message));
  if (!answer) return;
  DBusMessageIter out, spaces, space, keys, entry;
  dbus_message_iter_init_append(answer.get(), &out);
  dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sa{sv}}", &spaces);
  if (wanted(names, kAppearance)) {
    dbus_message_iter_open_container(&spaces, DBUS_TYPE_DICT_ENTRY, nullptr, &space);
    dbus_message_iter_append_basic(&space, DBUS_TYPE_STRING, &kAppearance);
    dbus_message_iter_open_container(&space, DBUS_TYPE_ARRAY, "{sv}", &keys);
    for (const char *key : kKeys) {
      dbus_message_iter_open_container(&keys, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
      dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
      append_value(&entry, key);
      dbus_message_iter_close_container(&keys, &entry);
    }
    dbus_message_iter_close_container(&space, &keys);
    dbus_message_iter_close_container(&spaces, &space);
  }
  dbus_message_iter_close_container(&out, &spaces);
  bus_->send(std::move(answer));
}

// The only property of both interfaces.
void Portal::version(DBusMessage *message) {
  constexpr dbus_uint32_t kVersion = 1;
  const bool all = dbus_message_has_member(message, "GetAll");
  const char *interface = nullptr, *name = "version";
  if (all ? !dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID)
          : !dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &interface, DBUS_TYPE_STRING, &name, DBUS_TYPE_INVALID))
    return error(message, DBUS_ERROR_INVALID_ARGS, "an interface and a name are needed");
  if (std::string_view(name) != "version") return error(message, DBUS_ERROR_UNKNOWN_PROPERTY, "there is no such property");
  Message answer(dbus_message_new_method_return(message));
  if (!answer) return;
  DBusMessageIter it, dict, entry, value;
  dbus_message_iter_init_append(answer.get(), &it);
  if (all) {
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
  }
  dbus_message_iter_open_container(all ? &entry : &it, DBUS_TYPE_VARIANT, "u", &value);
  dbus_message_iter_append_basic(&value, DBUS_TYPE_UINT32, &kVersion);
  dbus_message_iter_close_container(all ? &entry : &it, &value);
  if (all) {
    dbus_message_iter_close_container(&dict, &entry);
    dbus_message_iter_close_container(&it, &dict);
  }
  bus_->send(std::move(answer));
}

void Portal::open(DBusMessage *message, Request::Kind kind) {
  auto request = read_request(message, kind);
  if (!request) return error(message, DBUS_ERROR_INVALID_ARGS, "wrong arguments");
  if (dialogs_.size() >= kMostDialogs) return bus_->send(make_answer(message, Response::Failed, {}, nullptr));
  dialogs_.push_back(std::make_unique<FileDialog>(std::move(*request), types_, Message(dbus_message_ref(message))));
}

void Portal::work() {
  // One may ask whether to replace a file; others can come meanwhile, but none goes away.
  for (auto it = dialogs_.begin(); it != dialogs_.end();) {
    Message answer = (*it)->look();
    if (answer) {
      bus_->send(std::move(answer));
      it = dialogs_.erase(it);
    } else {
      ++it;
    }
  }
}

}  // namespace nde
