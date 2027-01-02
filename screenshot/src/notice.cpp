// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "notice.hpp"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

#include "apps.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "mime.hpp"
#include "run_app.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {
constexpr const char *kNotify = "org.freedesktop.Notifications", *kNotifyPath = "/org/freedesktop/Notifications";
}  // namespace

Notice::Notice(const fs::path &file) : file_(file) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *message) { return hear(message); });
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-screenshot: no notification: %s\n", error.what());
    return;
  }
  bus_->listen(std::string("type='signal',sender='") + kNotify + "',interface='" + kNotify + "',member='ActionInvoked'");
  send();
}

void Notice::send() {
  Message m = method_call(kNotify, kNotifyPath, kNotify, "Notify");
  if (!m) return;
  const std::string shown = printable(file_.filename().string()), place = file_address(file_);
  const char *app = "nexo-screenshot", *icon = "applets-screenshooter", *title = _("Picture of the screen"), *body = shown.c_str();
  const dbus_uint32_t replaces = 0;
  const dbus_int32_t as_usual = -1;
  DBusMessageIter it, array, entry, variant;
  dbus_message_iter_init_append(m.get(), &it);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &app);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &replaces);
  for (const char **text : {&icon, &title, &body}) dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, text);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &array);
  const char *action = "default", *label = _("Open"), *other = "edit", *other_label = _("Edit");
  for (const char **text : {&action, &label, &other, &other_label}) dbus_message_iter_append_basic(&array, DBUS_TYPE_STRING, text);
  dbus_message_iter_close_container(&it, &array);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &array);
  dbus_message_iter_open_container(&array, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
  const char *hint = "image-path", *address = place.c_str();
  dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &hint);
  dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &variant);
  dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &address);
  dbus_message_iter_close_container(&entry, &variant);
  dbus_message_iter_close_container(&array, &entry);
  dbus_message_iter_close_container(&it, &array);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &as_usual);
  bus_->call(std::move(m), [this](DBusMessage *answer) {
    DBusMessageIter number;
    if (answer && dbus_message_iter_init(answer, &number)) id_ = read_basic<dbus_uint32_t>(&number, DBUS_TYPE_UINT32);
  });
}

bool Notice::hear(DBusMessage *message) {
  if (!dbus_message_is_signal(message, kNotify, "ActionInvoked")) return false;
  dbus_uint32_t id = 0;
  const char *action = nullptr;
  if (dbus_message_get_args(message, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_STRING, &action, DBUS_TYPE_INVALID) && id_ == id) {
    if (std::string_view(action) == "edit") {
      if (const int error = launch({"nexo-screenshot", "--edit=" + file_.string()}, {}))
        std::fprintf(stderr, "nexo-screenshot: cannot start the editor: %s\n", std::strerror(error));
      return true;
    }
    Apps apps;
    apps.load(data_folders(), AppContext::from_environment());
    open_file(apps, file_, "image/png");
  }
  return true;
}

}  // namespace nde
