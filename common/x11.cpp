// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "x11.hpp"

#include <cstring>

namespace nde {

std::string lower(std::string s) {
  for (char &ch : s)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return s;
}

X11::X11() {
  int number = 0;
  conn_.reset(xcb_connect(nullptr, &number));
  if (xcb_connection_has_error(conn_.get())) return;
  auto it = xcb_setup_roots_iterator(xcb_get_setup(conn_.get()));
  for (int i = 0; i < number && it.rem > 1; ++i) xcb_screen_next(&it);
  root_ = it.data->root;
  active_window_ = atom("_NET_ACTIVE_WINDOW");
}

xcb_atom_t X11::atom(const char *name) const {
  const Reply<xcb_intern_atom_reply_t> reply(xcb_intern_atom_reply(
      conn_.get(),
      xcb_intern_atom(conn_.get(), 0, static_cast<std::uint16_t>(std::strlen(name)), name),
      nullptr));
  return reply ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
}

std::vector<std::uint32_t> X11::values(xcb_window_t w, xcb_atom_t property, xcb_atom_t type,
                                       std::uint32_t max) const {
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      conn_.get(), xcb_get_property(conn_.get(), 0, w, property, type, 0, max), nullptr));
  if (!reply || reply->format != 32) return {};
  std::vector<std::uint32_t> out(
      static_cast<std::size_t>(xcb_get_property_value_length(reply.get())) / 4);
  if (!out.empty()) std::memcpy(out.data(), xcb_get_property_value(reply.get()), out.size() * 4);
  return out;
}

std::string X11::text(xcb_window_t w, xcb_atom_t property) const {
  constexpr std::uint32_t kMaxText = 256;  // in units of 4 bytes
  const Reply<xcb_get_property_reply_t> reply(xcb_get_property_reply(
      conn_.get(),
      xcb_get_property(conn_.get(), 0, w, property, XCB_GET_PROPERTY_TYPE_ANY, 0, kMaxText),
      nullptr));
  if (!reply || reply->format != 8) return {};
  return {static_cast<const char *>(xcb_get_property_value(reply.get())),
          static_cast<std::size_t>(xcb_get_property_value_length(reply.get()))};
}

X11::Class X11::class_of(xcb_window_t w) const {
  // Two strings, each with its NUL.
  const std::string both = text(w, XCB_ATOM_WM_CLASS);
  const auto nul = both.find('\0');
  if (nul == std::string::npos) return {both, both};
  return {both.substr(0, nul), both.c_str() + nul + 1};
}

void X11::ask(xcb_window_t w, xcb_atom_t type, const std::array<std::uint32_t, 5> &data) const {
  if (!ok()) return;
  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = w;
  message.type = type;
  std::memcpy(message.data.data32, data.data(), sizeof(message.data.data32));
  xcb_send_event(conn_.get(), 0, root_,
                 XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                 reinterpret_cast<const char *>(&message));  // the wire format of events
  xcb_flush(conn_.get());
}

void X11::activate(xcb_window_t w) const {
  constexpr std::uint32_t kFromUser = 2;  // the user asked for it, not a program
  if (w != XCB_WINDOW_NONE) ask(w, active_window_, {kFromUser, 0, 0, 0, 0});
}

}  // namespace nde
