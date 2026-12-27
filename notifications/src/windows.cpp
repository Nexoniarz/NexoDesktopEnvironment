// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "windows.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace nde {

namespace {

struct Free {
  void operator()(void *p) const noexcept { std::free(p); }
};
template <typename T>
using Reply = std::unique_ptr<T, Free>;

constexpr std::uint32_t kMaxWindows = 4096;

std::string lower(std::string s) {
  for (char &ch : s)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return s;
}

std::vector<std::uint32_t> values(xcb_connection_t *c, xcb_window_t w, xcb_atom_t property,
                                  xcb_atom_t type, std::uint32_t max) {
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      c, xcb_get_property(c, 0, w, property, type, 0, max), nullptr));
  if (!reply || reply->format != 32) return {};
  std::vector<std::uint32_t> out(
      static_cast<std::size_t>(xcb_get_property_value_length(reply.get())) / 4);
  if (!out.empty()) std::memcpy(out.data(), xcb_get_property_value(reply.get()), out.size() * 4);
  return out;
}

}  // namespace

Windows::Windows() {
  int number = 0;
  conn_.reset(xcb_connect(nullptr, &number));
  if (xcb_connection_has_error(conn_.get())) return;
  auto it = xcb_setup_roots_iterator(xcb_get_setup(conn_.get()));
  for (int i = 0; i < number && it.rem > 1; ++i) xcb_screen_next(&it);
  root_ = it.data->root;
  client_list_ = atom("_NET_CLIENT_LIST_STACKING");
  pid_ = atom("_NET_WM_PID");
  active_ = atom("_NET_ACTIVE_WINDOW");
}

xcb_atom_t Windows::atom(const char *name) const {
  const Reply<xcb_intern_atom_reply_t> reply(xcb_intern_atom_reply(
      conn_.get(),
      xcb_intern_atom(conn_.get(), 0, static_cast<std::uint16_t>(std::strlen(name)), name),
      nullptr));
  return reply ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
}

std::string Windows::class_of(xcb_window_t w) const {
  constexpr std::uint32_t kMaxClass = 64;  // in units of 4 bytes
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      conn_.get(),
      xcb_get_property(conn_.get(), 0, w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 0, kMaxClass),
      nullptr));
  if (!reply || reply->format != 8) return {};
  // Two strings, each with its NUL: the instance and the class.
  const std::string both(static_cast<const char *>(xcb_get_property_value(reply.get())),
                         static_cast<std::size_t>(xcb_get_property_value_length(reply.get())));
  const auto nul = both.find('\0');
  if (nul == std::string::npos) return lower(both);
  return lower(std::string(both.c_str() + nul + 1));
}

xcb_window_t Windows::find(const Notification &n) const {
  if (root_ == XCB_WINDOW_NONE) return XCB_WINDOW_NONE;
  // Every client gets events about the keyboard, asked for or not.
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(conn_.get())}) {}
  std::vector<std::uint32_t> list =
      values(conn_.get(), root_, client_list_, XCB_ATOM_WINDOW, kMaxWindows);
  std::ranges::reverse(list);  // the topmost window of a program first

  if (n.sender_pid != 0)
    for (const xcb_window_t w : list) {
      const auto pid = values(conn_.get(), w, pid_, XCB_ATOM_CARDINAL, 1);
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
      if (class_of(w) == name) return w;
  return XCB_WINDOW_NONE;
}

void Windows::activate(xcb_window_t window) const {
  if (root_ == XCB_WINDOW_NONE || window == XCB_WINDOW_NONE) return;
  constexpr std::uint32_t kFromUser = 2;  // the user asked for it, not a program
  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = window;
  message.type = active_;
  message.data.data32[0] = kFromUser;
  xcb_send_event(conn_.get(), 0, root_,
                 XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                 reinterpret_cast<const char *>(&message));
  xcb_flush(conn_.get());
}

}  // namespace nde
