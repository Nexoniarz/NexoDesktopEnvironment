// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "service.hpp"

#include <array>
#include <stdexcept>
#include <utility>

#include "settings_client.hpp"

namespace nde {

namespace {

constexpr const char *kProperties = "org.freedesktop.DBus.Properties";
constexpr const char *kInvalid = "org.freedesktop.DBus.Error.InvalidArgs";

const char *signature_of(const Store::Value &value) {
  constexpr std::array<const char *, 3> kSignatures{"b", "u", "s"};  // as in Store::Value
  static_assert(std::variant_size_v<Store::Value> == kSignatures.size());
  return kSignatures.at(value.index());
}

void append(DBusMessageIter *it, const Store::Value &value) {
  DBusMessageIter variant;
  dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, signature_of(value), &variant);
  if (const bool *on = std::get_if<bool>(&value)) {
    const dbus_bool_t v = *on;
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
  } else if (const auto *number = std::get_if<std::uint32_t>(&value)) {
    const dbus_uint32_t v = *number;
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &v);
  } else {
    const char *v = std::get<std::string>(value).c_str();
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
  }
  dbus_message_iter_close_container(it, &variant);
}

void append_entry(DBusMessageIter *dict, const Store::Setting &setting) {
  DBusMessageIter entry;
  const char *name = setting.name.c_str();
  dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
  dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
  append(&entry, setting.value);
  dbus_message_iter_close_container(dict, &entry);
}

}  // namespace

Service::Service(Store &store, std::function<void(const std::string &)> changed,
                 std::function<void()> lost)
    : store_(store), changed_(std::move(changed)), lost_(std::move(lost)),
      bus_(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); }) {
  if (bus_.request_name(kSettingsService, DBUS_NAME_FLAG_DO_NOT_QUEUE) !=
      DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    throw std::runtime_error("another one is running already");
  bus_.dispatch();
}

bool Service::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, DBUS_INTERFACE_LOCAL, "Disconnected")) {
    lost_();
    return true;
  }
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL ||
      !dbus_message_has_path(message, kSettingsPath))
    return false;
  if (dbus_message_is_method_call(message, kProperties, "Get")) get(message);
  else if (dbus_message_is_method_call(message, kProperties, "GetAll")) get_all(message);
  else if (dbus_message_is_method_call(message, kProperties, "Set")) set(message);
  else if (dbus_message_is_method_call(message, DBUS_INTERFACE_INTROSPECTABLE, "Introspect"))
    introspect(message);
  else return false;
  return true;
}

void Service::error(DBusMessage *to, const char *name, const char *text) {
  bus_.send(Message(dbus_message_new_error(to, name, text)));
}

void Service::get(DBusMessage *message) {
  const char *interface = nullptr, *name = nullptr;
  if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &interface, DBUS_TYPE_STRING,
                             &name, DBUS_TYPE_INVALID))
    return error(message, kInvalid, "an interface and a name are needed");
  const Store::Setting *setting = store_.find(name);
  if (!setting) return error(message, DBUS_ERROR_UNKNOWN_PROPERTY, "there is no such setting");
  Message reply(dbus_message_new_method_return(message));
  if (!reply) return;
  DBusMessageIter it;
  dbus_message_iter_init_append(reply.get(), &it);
  append(&it, setting->value);
  bus_.send(std::move(reply));
}

void Service::get_all(DBusMessage *message) {
  Message reply(dbus_message_new_method_return(message));
  if (!reply) return;
  DBusMessageIter it, dict;
  dbus_message_iter_init_append(reply.get(), &it);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
  for (const Store::Setting &setting : store_.all()) append_entry(&dict, setting);
  dbus_message_iter_close_container(&it, &dict);
  bus_.send(std::move(reply));
}

void Service::set(DBusMessage *message) {
  DBusMessageIter it, variant;
  if (!dbus_message_has_signature(message, "ssv") || !dbus_message_iter_init(message, &it))
    return error(message, kInvalid, "an interface, a name and a value are needed");
  dbus_message_iter_next(&it);
  const std::string name = read_string(&it);
  dbus_message_iter_next(&it);
  dbus_message_iter_recurse(&it, &variant);
  Store::Result result = Store::Result::Wrong;
  if (const auto on = read_basic<dbus_bool_t>(&variant, DBUS_TYPE_BOOLEAN))
    result = store_.set(name, *on != 0);
  else if (const auto number = read_basic<dbus_uint32_t>(&variant, DBUS_TYPE_UINT32))
    result = store_.set(name, std::uint32_t{*number});
  else if (const auto text = read_basic<const char *>(&variant, DBUS_TYPE_STRING))
    result = store_.set(name, std::string(*text));
  switch (result) {
    case Store::Result::Unknown:
      return error(message, DBUS_ERROR_UNKNOWN_PROPERTY, "there is no such setting");
    case Store::Result::Wrong:
      return error(message, kInvalid, "the value has another type or is out of range");
    case Store::Result::Changed:
    case Store::Result::NotSaved: {
      // One that can't be saved still holds until the session ends.
      Message signal(dbus_message_new_signal(kSettingsPath, kProperties, "PropertiesChanged"));
      if (signal) {
        const char *interface = kSettingsService;
        DBusMessageIter out, dict;
        dbus_message_iter_init_append(signal.get(), &out);
        dbus_message_iter_append_basic(&out, DBUS_TYPE_STRING, &interface);
        dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &dict);
        append_entry(&dict, *store_.find(name));
        dbus_message_iter_close_container(&out, &dict);
        dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "s", &dict);
        dbus_message_iter_close_container(&out, &dict);
        bus_.send(std::move(signal));
      }
      changed_(name);
      break;
    }
    case Store::Result::Same: break;
  }
  if (result == Store::Result::NotSaved)
    return error(message, DBUS_ERROR_FAILED, "the setting holds, but can't be saved");
  if (!dbus_message_get_no_reply(message))
    bus_.send(Message(dbus_message_new_method_return(message)));
}

void Service::introspect(DBusMessage *message) {
  std::string xml = DBUS_INTROSPECT_1_0_XML_DOCTYPE_DECL_NODE "<node><interface name=\"";
  xml += std::string(kSettingsService) + "\">";
  for (const Store::Setting &s : store_.all())
    xml += "<property name=\"" + s.name + "\" type=\"" +
           signature_of(s.value) + "\" access=\"readwrite\"/>";
  xml += "</interface></node>";
  Message reply(dbus_message_new_method_return(message));
  const char *text = xml.c_str();
  if (reply) dbus_message_append_args(reply.get(), DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
  bus_.send(std::move(reply));
}

}  // namespace nde
