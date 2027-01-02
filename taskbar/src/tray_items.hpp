// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The icons that programs show in the tray over D-Bus (StatusNotifierItem, as KDE,
// Qt, Electron and libappindicator speak it) and their menus (dbusmenu).
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "dbus.hpp"
#include "tasks.hpp"

namespace nde {

struct TrayItem {
  std::string service, path;  // where it is on the bus
  std::string title, tooltip;
  std::string icon;           // a name or a file
  IconPixels pixels;          // or this
  std::string menu;           // the object with the menu; empty: it shows its own
  bool only_menu = false;     // a click opens the menu, too
  bool passive = false;       // nothing to tell at the moment
  bool attention = false;
  bool ready = false;         // it has told about itself
};

struct TrayMenuEntry {
  int id = 0;
  std::string label;
  std::string icon;
  bool separator = false, enabled = true;
  bool can_check = false, checked = false;
  std::vector<TrayMenuEntry> children;
};

class TrayItems {
 public:
  using Item = std::shared_ptr<TrayItem>;

  explicit TrayItems(std::function<void()> changed);

  const std::vector<Item> &all() const { return items_; }

  enum class Click { Left, Middle };
  // `open_menu` is called instead when the item has nothing but a menu.
  void click(const Item &item, Click click, int x, int y, std::function<void()> open_menu);
  void scroll(const Item &item, int steps, bool horizontal);
  // For items without a menu on the bus: they show one themselves.
  void ask_for_menu(const Item &item, int x, int y);
  // `done` isn't called if the item goes away or doesn't answer.
  void load_menu(const Item &item, std::function<void(std::vector<TrayMenuEntry>)> done);
  void choose(const Item &item, int entry);

 private:
  bool handle(DBusMessage *message);
  bool handle_watcher(DBusMessage *message);
  void read_watcher();
  void add(const std::string &name);
  void remove_service(const std::string &service);
  void refresh(const Item &item);
  void read(TrayItem &item, DBusMessage *answer);
  void emit(const char *signal, const std::string &name);
  void menu_event(const Item &item, int entry, const char *event);

  std::function<void()> changed_;
  std::vector<Item> items_;
  bool watcher_ = false;  // programs register with us, not with another desktop
  DBus bus_;              // the last member: its handler uses the others
};

}  // namespace nde
