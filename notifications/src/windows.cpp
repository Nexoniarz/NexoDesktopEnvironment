// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "windows.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace nde {

namespace {
constexpr std::uint32_t kMaxWindows = 4096;
}

Windows::Windows() {
  if (!x_.ok()) return;
  client_list_ = x_.atom("_NET_CLIENT_LIST_STACKING");
  pid_ = x_.atom("_NET_WM_PID");
}

xcb_window_t Windows::find(const Notification &n) const {
  if (!x_.ok()) return XCB_WINDOW_NONE;
  // Every client gets events about the keyboard, asked for or not.
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) {}
  std::vector<std::uint32_t> list = x_.values(x_.root(), client_list_, XCB_ATOM_WINDOW, kMaxWindows);
  std::ranges::reverse(list);  // the topmost window of a program first

  if (n.sender_pid != 0)
    for (const xcb_window_t w : list) {
      const auto pid = x_.values(w, pid_, XCB_ATOM_CARDINAL, 1);
      if (!pid.empty() && pid[0] == n.sender_pid) return w;
    }

  // Another process may have sent it, such as notify-send in a script. The
  // class is usually the desktop file's name, or the last part of it.
  std::vector<std::string> names;
  if (!n.desktop_entry.empty()) {
    names.push_back(lower(n.desktop_entry));
    if (const auto dot = names[0].rfind('.'); dot != std::string::npos)
      names.push_back(names[0].substr(dot + 1));
  }
  if (!n.app_name.empty()) names.push_back(lower(n.app_name));
  for (const std::string &name : names)
    for (const xcb_window_t w : list)
      if (lower(x_.class_of(w).name) == name) return w;
  return XCB_WINDOW_NONE;
}

}  // namespace nde
