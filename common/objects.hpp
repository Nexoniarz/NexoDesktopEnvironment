// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Values from D-Bus, and a copy of a service's objects that follows it.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <variant>
#include <vector>

#include "dbus.hpp"

namespace nde {

// Whole numbers of every size are int64, and others are rounded to it; paths and byte arrays are strings.
// Lists of dictionaries become the "address" of each, with its "prefix": NetworkManager has such.
// Lists of byte arrays are lists of strings, up to their NUL.
// What we have no use for is monostate.
using Value = std::variant<std::monostate, bool, std::int64_t, std::string, std::vector<std::string>>;
Value read_value(DBusMessageIter *it);

using Properties = std::map<std::string, Value>;

// The value, or an empty one if it is missing or of another type.
template <typename T>
T get(const Properties &properties, const std::string &name, T otherwise = {}) {
  const auto it = properties.find(name);
  const T *value = it == properties.end() ? nullptr : std::get_if<T>(&it->second);
  return value ? *value : otherwise;
}

// org.freedesktop.DBus.Properties.Set, for a bool, a string or a uint32
Message set_property(const std::string &service, const std::string &path, const char *interface,
                     const char *name, const Value &value);

// All objects of a service on the system bus that has an ObjectManager.
class ObjectTree {
 public:
  // `changed` comes a moment after changes, once for all of them; `now` at
  // once for each property. Without the bus or the service it stays empty.
  struct Handlers {
    std::function<void()> changed;
    std::function<void(const std::string &path, const std::string &interface,
                       const std::string &name, const Value &value)> now;
    std::function<void(DBusMessage *signal)> signal{};  // others of the service that bus() listens for
  };
  // `start`: looking for the service the first time may start it. Later it isn't
  // started again, as somebody may have stopped it.
  ObjectTree(std::string service, const char *manager_path, Handlers handlers, bool start = false);
  ~ObjectTree();
  ObjectTree(const ObjectTree &) = delete;
  ObjectTree &operator=(const ObjectTree &) = delete;

  using Interfaces = std::map<std::string, Properties>;
  const std::map<std::string, Interfaces> &all() const { return objects_; }
  // nullptr if there is none
  const Properties *find(const std::string &path, const std::string &interface) const;
  DBus *bus() const { return bus_.get(); }
  bool available() const { return !owner_.empty(); }  // the service runs, and has told what it has

 private:
  bool handle(DBusMessage *message);
  void load(bool start = false);
  void read_object(const std::string &path, DBusMessageIter *interfaces);
  void report();
  static void on_report(void *self);

  const std::string service_, manager_path_;
  Handlers handlers_;
  std::map<std::string, Interfaces> objects_;
  std::string owner_;  // the service's unique name; signals of others don't count
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
