// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What xdg-desktop-portal asks of a desktop: its look, and windows for files.
#pragma once

#include <functional>
#include <list>
#include <memory>
#include <string>

#include "dbus.hpp"
#include "file_dialog.hpp"
#include "mime.hpp"
#include "settings_client.hpp"

namespace nde {

class Portal {
 public:
  // Throws std::runtime_error if there is another one, or no bus.
  explicit Portal(std::function<void()> lost);

  void work();  // answers for windows that are done; from the main loop

 private:
  struct Shown {
    std::uint32_t scheme = 0;  // as the portal has it: 1 dark, 2 light
    unsigned accent = 0;       // RRGGBB
    bool operator==(const Shown &) const = default;
  };
  static Shown now(const SettingsClient &settings);
  void look_changed();
  void tell(const char *key);
  void append_value(DBusMessageIter *to, const std::string &key) const;
  bool handle(DBusMessage *message);
  void read(DBusMessage *message);
  void read_all(DBusMessage *message);
  void version(DBusMessage *message);
  void open(DBusMessage *message, Request::Kind kind);
  void error(DBusMessage *to, const char *name, const char *text);

  std::function<void()> lost_;
  MimeTypes types_;
  std::list<std::unique_ptr<FileDialog>> dialogs_;
  Shown shown_;
  std::unique_ptr<DBus> bus_;
  std::unique_ptr<SettingsClient> settings_;  // last: it may report while it is made
};

}  // namespace nde
