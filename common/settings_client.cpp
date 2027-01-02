// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "settings_client.hpp"

#include <stdexcept>
#include <utility>


namespace nde {

SettingsClient::SettingsClient(std::function<void()> changed) : changed_(std::move(changed)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;  // available() says so
  }
  const std::string service = kSettingsService;
  bus_->listen("type='signal',sender='" + service +
               "',interface='org.freedesktop.DBus.Properties'");
  bus_->listen("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" +
               service + "'");
  load();
}

void SettingsClient::load() {
  Message m = method_call(kSettingsService, kSettingsPath, "org.freedesktop.DBus.Properties",
                          "GetAll");
  const char *interface = kSettingsService;
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID);
  bus_->call(std::move(m), [this](DBusMessage *answer) {
    values_.clear();
    owner_.clear();
    DBusMessageIter it;
    if (answer && dbus_message_iter_init(answer, &it)) {
      const char *sender = dbus_message_get_sender(answer);
      owner_ = sender ? sender : "";
      read_dict(&it, [this](const std::string &name, DBusMessageIter *value) {
        values_[name] = read_value(value);
      });
    }
    report();
  });
}

bool SettingsClient::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, "org.freedesktop.DBus", "NameOwnerChanged") &&
      dbus_message_has_sender(message, "org.freedesktop.DBus")) {
    const char *name = nullptr, *before = nullptr, *after = nullptr;
    if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before,
                               DBUS_TYPE_STRING, &after, DBUS_TYPE_INVALID))
      return true;
    if (*after) {
      load();
    } else {  // not asked again: that would start it when it was ended on purpose
      values_.clear();
      owner_.clear();
      report();
    }
    return true;
  }
  const char *sender = dbus_message_get_sender(message);
  DBusMessageIter it;
  if (!dbus_message_is_signal(message, "org.freedesktop.DBus.Properties", "PropertiesChanged") ||
      !sender || owner_ != sender || !dbus_message_iter_init(message, &it))
    return false;
  if (read_string(&it) != kSettingsService || !dbus_message_iter_next(&it)) return true;
  read_dict(&it, [this](const std::string &name, DBusMessageIter *value) {
    values_[name] = read_value(value);
  });
  report();
  return true;
}

void SettingsClient::report() {
  if (available()) {
    use_look(look());
    use_icons(text(kIconTheme));
  }
  changed_();
}

Look SettingsClient::look() const {
  return {.theme = text(kTheme), .accent = text(kAccent), .corners = corners_for(text(kStyle), text(kCorners), text(kStyleCorners)), .style = text(kStyle),
          .font = text(kFont), .fixed_font = text(kFixedFont), .clear_text = on(kClearText)};
}

void SettingsClient::set(const char *name, const Value &value) {
  if (bus_) bus_->send(set_property(kSettingsService, kSettingsPath, kSettingsService, name, value));
}

}  // namespace nde
