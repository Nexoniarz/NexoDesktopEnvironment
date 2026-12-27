// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "bus.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "text.hpp"

namespace nde {

namespace {

constexpr const char *kName = "org.freedesktop.Notifications";
constexpr const char *kPath = "/org/freedesktop/Notifications";
constexpr const char *kNotifySignature = "susssasa{sv}i";

constexpr std::size_t kMaxActions = 6;
constexpr int kMaxPictureSide = 2048;
constexpr int kBusTimeoutMs = 1000;

struct Unref {
  void operator()(DBusMessage *m) const noexcept { dbus_message_unref(m); }
};
using Message = std::unique_ptr<DBusMessage, Unref>;

class Error {
 public:
  Error() { dbus_error_init(&error_); }
  ~Error() { dbus_error_free(&error_); }
  Error(const Error &) = delete;
  Error &operator=(const Error &) = delete;
  DBusError *get() { return &error_; }
  std::string text() const { return error_.message ? error_.message : "unknown error"; }

 private:
  DBusError error_;
};

std::string read_string(DBusMessageIter *it) {
  if (dbus_message_iter_get_arg_type(it) != DBUS_TYPE_STRING) return {};
  const char *text = "";
  dbus_message_iter_get_basic(it, &text);
  return text;
}

template <typename T>
std::optional<T> read_basic(DBusMessageIter *it, int type) {
  if (dbus_message_iter_get_arg_type(it) != type) return std::nullopt;
  T value{};
  dbus_message_iter_get_basic(it, &value);
  return value;
}

// image-data: (iiibiiay) width, height, rowstride, alpha, bits, channels, bytes.
// The numbers come from another program and are checked against the bytes.
Picture read_picture(DBusMessageIter *variant) {
  if (dbus_message_iter_get_arg_type(variant) != DBUS_TYPE_STRUCT) return {};
  DBusMessageIter it;
  dbus_message_iter_recurse(variant, &it);
  const auto next_int = [&] {
    const auto v = read_basic<dbus_int32_t>(&it, DBUS_TYPE_INT32);
    dbus_message_iter_next(&it);
    return v.value_or(-1);
  };
  const int width = next_int(), height = next_int(), stride = next_int();
  dbus_message_iter_next(&it);  // alpha: follows from the number of channels
  const int bits = next_int(), channels = next_int();
  if (width < 1 || height < 1 || width > kMaxPictureSide || height > kMaxPictureSide ||
      bits != 8 || (channels != 3 && channels != 4) || stride < width * channels)
    return {};
  if (dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY ||
      dbus_message_iter_get_element_type(&it) != DBUS_TYPE_BYTE)
    return {};
  DBusMessageIter bytes;
  dbus_message_iter_recurse(&it, &bytes);
  const std::uint8_t *data = nullptr;
  int size = 0;
  dbus_message_iter_get_fixed_array(&bytes, &data, &size);
  const std::int64_t row = std::int64_t{width} * channels;
  if (!data || size < std::int64_t{stride} * (height - 1) + row) return {};  // the last row may be short

  Picture p{width, height, channels, {}};
  p.pixels.reserve(static_cast<std::size_t>(row * height));
  for (int y = 0; y < height; ++y) {
    const std::uint8_t *start = data + std::ptrdiff_t{stride} * y;
    p.pixels.insert(p.pixels.end(), start, start + row);
  }
  return p;
}

void read_hints(DBusMessageIter *array, Notification &n) {
  DBusMessageIter dict;
  std::string icon_file;
  Picture old_picture;  // "icon_data" counts only when nothing better is there
  for (dbus_message_iter_recurse(array, &dict);
       dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY;
       dbus_message_iter_next(&dict)) {
    DBusMessageIter entry, value;
    dbus_message_iter_recurse(&dict, &entry);
    const std::string key = read_string(&entry);
    dbus_message_iter_next(&entry);
    if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_VARIANT) continue;
    dbus_message_iter_recurse(&entry, &value);
    if (key == "urgency") {
      const auto level = read_basic<unsigned char>(&value, DBUS_TYPE_BYTE).value_or(1);
      n.urgency = level == 0 ? Urgency::Low : level == 2 ? Urgency::Critical : Urgency::Normal;
    } else if (key == "desktop-entry") {
      n.desktop_entry = read_string(&value);
    } else if (key == "image-path" || key == "image_path") {
      icon_file = read_string(&value);
    } else if (key == "image-data" || key == "image_data") {
      n.picture = read_picture(&value);
    } else if (key == "icon_data") {
      old_picture = read_picture(&value);
    } else if (key == "resident") {
      n.resident = read_basic<dbus_bool_t>(&value, DBUS_TYPE_BOOLEAN).value_or(0) != 0;
    }
  }
  if (!icon_file.empty()) n.icon = icon_file;
  if (n.picture.pixels.empty() && n.icon.empty()) n.picture = std::move(old_picture);
}

}  // namespace

Bus::Bus(Handlers handlers, bool replace) : handlers_(std::move(handlers)) {
  Error error;
  conn_ = dbus_bus_get_private(DBUS_BUS_SESSION, error.get());
  if (!conn_) throw std::runtime_error("no session bus: " + error.text());
  dbus_connection_set_exit_on_disconnect(conn_, FALSE);

  const unsigned flags = DBUS_NAME_FLAG_ALLOW_REPLACEMENT | DBUS_NAME_FLAG_DO_NOT_QUEUE |
                         (replace ? DBUS_NAME_FLAG_REPLACE_EXISTING : 0U);
  const int result = dbus_bus_request_name(conn_, kName, flags, error.get());
  if (result != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER ||
      !dbus_connection_add_filter(conn_, on_message, this, nullptr) ||
      !dbus_connection_get_unix_fd(conn_, &fd_)) {
    dbus_connection_close(conn_);
    dbus_connection_unref(conn_);
    throw std::runtime_error("another program shows the notifications already (use --replace)");
  }
  Ntk::add_fd(fd_, NTK_READ, on_readable, this);
  on_readable(fd_, this);  // what came in while we asked for the name
}

Bus::~Bus() {
  Ntk::remove_fd(fd_);
  dbus_connection_remove_filter(conn_, on_message, this);
  dbus_connection_flush(conn_);
  dbus_connection_close(conn_);
  dbus_connection_unref(conn_);
}

void Bus::on_readable(int, void *self) {
  DBusConnection *conn = static_cast<Bus *>(self)->conn_;
  dbus_connection_read_write(conn, 0);
  while (dbus_connection_dispatch(conn) == DBUS_DISPATCH_DATA_REMAINS) {}
}

DBusHandlerResult Bus::on_message(DBusConnection *, DBusMessage *message, void *self) {
  return static_cast<Bus *>(self)->handle(message);
}

DBusHandlerResult Bus::handle(DBusMessage *m) {
  if (dbus_message_is_signal(m, DBUS_INTERFACE_LOCAL, "Disconnected") ||
      dbus_message_is_signal(m, DBUS_INTERFACE_DBUS, "NameLost")) {
    handlers_.lost();
    return DBUS_HANDLER_RESULT_HANDLED;
  }
  if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL ||
      !dbus_message_has_path(m, kPath))
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;

  if (dbus_message_is_method_call(m, kName, "Notify")) {
    handle_notify(m);
  } else if (dbus_message_is_method_call(m, kName, "CloseNotification")) {
    dbus_uint32_t id = 0;
    if (!dbus_message_get_args(m, nullptr, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID)) {
      reply_error(m, DBUS_ERROR_INVALID_ARGS, "expected an ID");
      return DBUS_HANDLER_RESULT_HANDLED;
    }
    handlers_.close(id);  // the specification has no error for unknown IDs
    reply(dbus_message_new_method_return(m));
  } else if (dbus_message_is_method_call(m, kName, "GetCapabilities")) {
    const char *list[] = {"actions", "body", "icon-static"};
    const char **pointer = list;
    DBusMessage *answer = dbus_message_new_method_return(m);
    if (answer)
      dbus_message_append_args(answer, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING, &pointer,
                               static_cast<int>(std::size(list)), DBUS_TYPE_INVALID);
    reply(answer);
  } else if (dbus_message_is_method_call(m, kName, "GetServerInformation")) {
    const char *name = "nexo-notify", *vendor = "Nexoniarz", *version = NDE_VERSION,
               *specification = "1.2";
    DBusMessage *answer = dbus_message_new_method_return(m);
    if (answer)
      dbus_message_append_args(answer, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &vendor,
                               DBUS_TYPE_STRING, &version, DBUS_TYPE_STRING, &specification,
                               DBUS_TYPE_INVALID);
    reply(answer);
  } else {
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;  // libdbus answers with an error
  }
  return DBUS_HANDLER_RESULT_HANDLED;
}

void Bus::handle_notify(DBusMessage *m) {
  if (!dbus_message_has_signature(m, kNotifySignature))
    return reply_error(m, DBUS_ERROR_INVALID_ARGS, "expected (susssasa{sv}i)");
  Notification n;
  DBusMessageIter it;
  dbus_message_iter_init(m, &it);
  n.app_name = plain_text(read_string(&it));
  dbus_message_iter_next(&it);
  const auto replaces = read_basic<dbus_uint32_t>(&it, DBUS_TYPE_UINT32).value_or(0);
  dbus_message_iter_next(&it);
  n.icon = read_string(&it);
  dbus_message_iter_next(&it);
  n.title = plain_text(read_string(&it));
  std::ranges::replace(n.title, '\n', ' ');
  dbus_message_iter_next(&it);
  n.body = plain_text(read_string(&it));
  dbus_message_iter_next(&it);

  // Pairs of a key and a label.
  DBusMessageIter list;
  dbus_message_iter_recurse(&it, &list);
  while (dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING) {
    const std::string key = read_string(&list);
    if (!dbus_message_iter_next(&list)) break;
    std::string label = plain_text(read_string(&list));
    std::ranges::replace(label, '\n', ' ');
    dbus_message_iter_next(&list);
    if (key == "default") n.has_default = true;
    else if (!label.empty() && n.actions.size() < kMaxActions) n.actions.push_back({key, label});
  }
  dbus_message_iter_next(&it);
  read_hints(&it, n);
  dbus_message_iter_next(&it);
  n.timeout_ms = read_basic<dbus_int32_t>(&it, DBUS_TYPE_INT32).value_or(-1);
  n.sender_pid = pid_of(dbus_message_get_sender(m));

  const dbus_uint32_t id = handlers_.notify(std::move(n), replaces);
  DBusMessage *answer = dbus_message_new_method_return(m);
  if (answer) dbus_message_append_args(answer, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
  reply(answer);
}

std::uint32_t Bus::pid_of(const char *sender) {
  if (!sender) return 0;
  const Message question(dbus_message_new_method_call(
      DBUS_SERVICE_DBUS, DBUS_PATH_DBUS, DBUS_INTERFACE_DBUS, "GetConnectionUnixProcessID"));
  if (!question ||
      !dbus_message_append_args(question.get(), DBUS_TYPE_STRING, &sender, DBUS_TYPE_INVALID))
    return 0;
  // The bus itself answers, at once; the sender can't make us wait.
  const Message answer(dbus_connection_send_with_reply_and_block(conn_, question.get(),
                                                                 kBusTimeoutMs, nullptr));
  dbus_uint32_t pid = 0;
  if (!answer ||
      !dbus_message_get_args(answer.get(), nullptr, DBUS_TYPE_UINT32, &pid, DBUS_TYPE_INVALID))
    return 0;
  return pid;
}

void Bus::reply(DBusMessage *message) {
  const Message owned(message);
  if (!owned) return;
  dbus_connection_send(conn_, owned.get(), nullptr);
  dbus_connection_flush(conn_);
}

void Bus::reply_error(DBusMessage *to, const char *name, const char *text) {
  reply(dbus_message_new_error(to, name, text));
}

void Bus::send_closed(std::uint32_t id, CloseReason reason) {
  DBusMessage *signal = dbus_message_new_signal(kPath, kName, "NotificationClosed");
  const auto why = static_cast<dbus_uint32_t>(reason);
  if (signal)
    dbus_message_append_args(signal, DBUS_TYPE_UINT32, &id, DBUS_TYPE_UINT32, &why,
                             DBUS_TYPE_INVALID);
  reply(signal);
}

void Bus::send_id_text(const char *signal_name, std::uint32_t id, const std::string &text) {
  DBusMessage *signal = dbus_message_new_signal(kPath, kName, signal_name);
  const char *value = text.c_str();
  if (signal)
    dbus_message_append_args(signal, DBUS_TYPE_UINT32, &id, DBUS_TYPE_STRING, &value,
                             DBUS_TYPE_INVALID);
  reply(signal);
}

void Bus::send_action(std::uint32_t id, const std::string &key) {
  send_id_text("ActionInvoked", id, key);
}

void Bus::send_token(std::uint32_t id, const std::string &token) {
  send_id_text("ActivationToken", id, token);
}

}  // namespace nde
