// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "objects.hpp"

#include <cmath>
#include <limits>
#include <NTK/Ntk.H>

#include <cstring>
#include <stdexcept>
#include <utility>

namespace nde {

namespace {

constexpr const char *kManager = "org.freedesktop.DBus.ObjectManager";
constexpr const char *kProperties = "org.freedesktop.DBus.Properties";
constexpr double kReportDelay = 0.05;
constexpr std::size_t kMaxObjects = 5000;  // hundreds of access points are normal in a town

template <typename T>
std::int64_t whole(DBusMessageIter *it) {
  T value{};
  dbus_message_iter_get_basic(it, &value);
  return static_cast<std::int64_t>(value);
}

void read_properties(DBusMessageIter *dict, Properties &into) {
  read_dict(dict, [&](const std::string &name, DBusMessageIter *value) {
    into[name] = read_value(value);
  });
}

// Calls `each` for the entries of a dictionary whose values are no variants.
void read_entries(DBusMessageIter *array,
                  const std::function<void(const std::string &, DBusMessageIter *)> &each) {
  if (dbus_message_iter_get_arg_type(array) != DBUS_TYPE_ARRAY) return;
  DBusMessageIter dict, entry;
  for (dbus_message_iter_recurse(array, &dict);
       dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&dict)) {
    dbus_message_iter_recurse(&dict, &entry);
    const std::string key = read_string(&entry);
    if (dbus_message_iter_next(&entry)) each(key, &entry);
  }
}

// The paths in UDisks' mount points, which are bytes with a NUL at the end.
std::vector<std::string> read_bytes(DBusMessageIter *item) {
  std::vector<std::string> out;
  for (; dbus_message_iter_get_arg_type(item) == DBUS_TYPE_ARRAY; dbus_message_iter_next(item)) {
    const Value one = read_value(item);
    if (const auto *text = std::get_if<std::string>(&one)) out.emplace_back(text->c_str());
  }
  return out;
}

// aa{sv}: { address: "192.0.2.7", prefix: 24 }, ...
std::vector<std::string> read_addresses(DBusMessageIter *item) {
  std::vector<std::string> out;
  for (; dbus_message_iter_get_arg_type(item) == DBUS_TYPE_ARRAY; dbus_message_iter_next(item)) {
    Properties one;
    read_properties(item, one);
    std::string address = get<std::string>(one, "address");
    if (address.empty()) continue;
    if (const auto prefix = get<std::int64_t>(one, "prefix", -1); prefix >= 0) address += "/" + std::to_string(prefix);
    out.push_back(std::move(address));
  }
  return out;
}

std::vector<std::string> read_nested(DBusMessageIter *item) {
  if (dbus_message_iter_get_arg_type(item) == DBUS_TYPE_ARRAY &&
      dbus_message_iter_get_element_type(item) == DBUS_TYPE_BYTE)
    return read_bytes(item);
  return read_addresses(item);
}

}  // namespace

Value read_value(DBusMessageIter *it) {
  switch (dbus_message_iter_get_arg_type(it)) {
    case DBUS_TYPE_BOOLEAN: return whole<dbus_bool_t>(it) != 0;
    case DBUS_TYPE_BYTE: return whole<unsigned char>(it);
    case DBUS_TYPE_INT16: return whole<dbus_int16_t>(it);
    case DBUS_TYPE_UINT16: return whole<dbus_uint16_t>(it);
    case DBUS_TYPE_INT32: return whole<dbus_int32_t>(it);
    case DBUS_TYPE_UINT32: return whole<dbus_uint32_t>(it);
    case DBUS_TYPE_INT64: return whole<dbus_int64_t>(it);
    case DBUS_TYPE_UINT64: return whole<dbus_uint64_t>(it);  // sizes; none reaches the half
    case DBUS_TYPE_DOUBLE: {
      constexpr double kMost = 1e15;  // all whole numbers up to it are exact
      const double number = read_basic<double>(it, DBUS_TYPE_DOUBLE).value_or(0);
      if (!(std::abs(number) < kMost)) return {};  // nor NaN
      return static_cast<std::int64_t>(std::llround(number));
    }
    case DBUS_TYPE_STRING:
    case DBUS_TYPE_OBJECT_PATH: return read_string(it);
    case DBUS_TYPE_ARRAY: {
      const int type = dbus_message_iter_get_element_type(it);
      DBusMessageIter item;
      dbus_message_iter_recurse(it, &item);
      if (type == DBUS_TYPE_BYTE) {
        const char *bytes = nullptr;
        int count = 0;
        dbus_message_iter_get_fixed_array(&item, &bytes, &count);
        return bytes && count > 0 ? std::string(bytes, static_cast<std::size_t>(count))
                                  : std::string();
      }
      if (type == DBUS_TYPE_ARRAY) return read_nested(&item);
      if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) return {};
      std::vector<std::string> list;
      for (; dbus_message_iter_get_arg_type(&item) == type; dbus_message_iter_next(&item))
        list.push_back(read_string(&item));
      return list;
    }
    default: return {};
  }
}

Message set_property(const std::string &service, const std::string &path, const char *interface,
                     const char *name, const Value &value) {
  const bool *on = std::get_if<bool>(&value);
  const auto *text = std::get_if<std::string>(&value);
  const auto *number = std::get_if<std::int64_t>(&value);
  if (!on && !text && !number) return nullptr;
  if (number && (*number < 0 || *number > std::numeric_limits<dbus_uint32_t>::max())) return nullptr;
  // libdbus ends the process over text that isn't UTF-8.
  if (text && !dbus_validate_utf8(text->c_str(), nullptr)) return nullptr;
  Message m = method_call(service, path, kProperties, "Set");
  if (!m) return m;
  DBusMessageIter it, variant;
  dbus_message_iter_init_append(m.get(), &it);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &interface);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &name);
  dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, on ? "b" : number ? "u" : "s",
                                   &variant);
  if (on) {
    const dbus_bool_t v = *on;
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_BOOLEAN, &v);
  } else if (number) {
    const auto v = static_cast<dbus_uint32_t>(*number);
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &v);
  } else {
    const char *v = text->c_str();
    dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &v);
  }
  dbus_message_iter_close_container(&it, &variant);
  return m;
}

ObjectTree::ObjectTree(std::string service, const char *manager_path, Handlers handlers)
    : service_(std::move(service)), manager_path_(manager_path), handlers_(std::move(handlers)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SYSTEM, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;  // a computer without a system bus has none of these services
  }
  const std::string from = "type='signal',sender='" + service_ + "',interface='";
  bus_->listen(from + kManager + "'");
  bus_->listen(from + kProperties + "'");
  bus_->listen("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" +
               service_ + "'");
  load();
}

ObjectTree::~ObjectTree() { Ntk::remove_timeout(on_report, this); }

const Properties *ObjectTree::find(const std::string &path, const std::string &interface) const {
  const auto object = objects_.find(path);
  if (object == objects_.end()) return nullptr;
  const auto it = object->second.find(interface);
  return it == object->second.end() ? nullptr : &it->second;
}

void ObjectTree::load() {
  Message m = method_call(service_, manager_path_, kManager, "GetManagedObjects");
  if (m) dbus_message_set_auto_start(m.get(), FALSE);  // looking doesn't start anything
  bus_->call(std::move(m), [this](DBusMessage *answer) {
    objects_.clear();
    owner_.clear();
    DBusMessageIter it;
    if (answer && dbus_message_iter_init(answer, &it)) {
      const char *sender = dbus_message_get_sender(answer);
      owner_ = sender ? sender : "";
      read_entries(&it, [this](const std::string &path, DBusMessageIter *interfaces) {
        read_object(path, interfaces);
      });
    }
    report();
  });
}

void ObjectTree::read_object(const std::string &path, DBusMessageIter *interfaces) {
  if (objects_.size() >= kMaxObjects && !objects_.contains(path)) return;
  read_entries(interfaces, [&](const std::string &interface, DBusMessageIter *properties) {
    Properties &into = objects_[path][interface];
    into.clear();
    read_properties(properties, into);
  });
}

bool ObjectTree::handle(DBusMessage *message) {
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_SIGNAL) return false;
  if (dbus_message_is_signal(message, "org.freedesktop.DBus", "NameOwnerChanged") &&
      dbus_message_has_sender(message, "org.freedesktop.DBus")) {
    load();
    return true;
  }
  const char *sender = dbus_message_get_sender(message);
  DBusMessageIter it;
  if (!sender || owner_ != sender || !dbus_message_iter_init(message, &it)) return false;
  if (dbus_message_is_signal(message, kManager, "InterfacesAdded")) {
    const std::string path = read_string(&it);
    if (dbus_message_iter_next(&it)) read_object(path, &it);
  } else if (dbus_message_is_signal(message, kManager, "InterfacesRemoved")) {
    const std::string path = read_string(&it);
    const auto object = objects_.find(path);
    if (object == objects_.end() || !dbus_message_iter_next(&it)) return true;
    const Value names = read_value(&it);
    if (const auto *list = std::get_if<std::vector<std::string>>(&names))
      for (const std::string &name : *list) object->second.erase(name);
    if (object->second.empty()) objects_.erase(object);
  } else if (dbus_message_is_signal(message, kProperties, "PropertiesChanged")) {
    const char *path = dbus_message_get_path(message);
    const auto object = objects_.find(path ? path : "");
    const std::string interface = read_string(&it);
    if (object == objects_.end() || !dbus_message_iter_next(&it)) return true;
    Properties &properties = object->second[interface];
    read_dict(&it, [&](const std::string &name, DBusMessageIter *value) {
      const Value &now = properties[name] = read_value(value);
      if (handlers_.now) handlers_.now(object->first, interface, name, now);
    });
    // Those that are no longer there, such as the strength of a signal nobody measures.
    if (dbus_message_iter_next(&it))
      if (const Value gone = read_value(&it); const auto *names = std::get_if<std::vector<std::string>>(&gone))
        for (const std::string &name : *names) properties.erase(name);
  } else {
    if (handlers_.signal) handlers_.signal(message);
    return handlers_.signal != nullptr;
  }
  report();
  return true;
}

void ObjectTree::report() {
  if (!Ntk::has_timeout(on_report, this)) Ntk::add_timeout(kReportDelay, on_report, this);
}

void ObjectTree::on_report(void *self) { static_cast<ObjectTree *>(self)->handlers_.changed(); }

}  // namespace nde
