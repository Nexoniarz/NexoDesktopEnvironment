// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "battery_alert.hpp"

#include <NTK/Ntk.H>

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>

#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr const char *kService = "org.freedesktop.Notifications";

void notify(const std::string &title, const std::string &body, const char *icon) {
  Message message = method_call(kService, "/org/freedesktop/Notifications", kService, "Notify");
  if (!message) return;
  const char *app = "nexo-taskbar", *title_text = title.c_str(), *body_text = body.c_str();
  const dbus_uint32_t replaces = 0;
  DBusMessageIter it, list, entry, value;
  dbus_message_iter_init_append(message.get(), &it);
  bool good = dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &app) &&
              dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &replaces) &&
              dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &icon) &&
              dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &title_text) &&
              dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &body_text) &&
              dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &list) &&
              dbus_message_iter_close_container(&it, &list);
  // Critical ones come through "do not disturb", and stay until they are closed.
  const char *urgency = "urgency";
  const unsigned char critical = 2;
  good = good && dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &list) &&
         dbus_message_iter_open_container(&list, DBUS_TYPE_DICT_ENTRY, nullptr, &entry) &&
         dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &urgency) &&
         dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "y", &value) &&
         dbus_message_iter_append_basic(&value, DBUS_TYPE_BYTE, &critical) &&
         dbus_message_iter_close_container(&entry, &value) && dbus_message_iter_close_container(&list, &entry) &&
         dbus_message_iter_close_container(&it, &list);
  const dbus_int32_t as_usual = -1;
  if (!good || !dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &as_usual)) return;
  try {
    static DBus bus(DBUS_BUS_SESSION, [](DBusMessage *) { return false; });
    bus.send(std::move(message));
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-taskbar: cannot send a notification: %s\n", error.what());
  }
}

}  // namespace

void BatteryAlert::look(const std::vector<Battery> &batteries) {
  for (const Battery &battery : batteries) {
    if (!battery.low || battery.charging) {
      told_.erase(battery.id);
      continue;
    }
    if (!told_.insert(battery.id).second) continue;
    notify(nde::format(_("%s: the battery is nearly empty"), battery_name(battery)), nde::format(_("%d%% are left."), battery.percent),
           "battery-caution");
  }
}

}  // namespace nde
