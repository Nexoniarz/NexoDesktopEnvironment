// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "embedded_tray.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <string>

namespace nde {

namespace {
constexpr std::size_t kMaxIcons = 64;
}

EmbeddedTray::EmbeddedTray(std::function<void()> changed) : changed_(std::move(changed)) {}

EmbeddedTray::~EmbeddedTray() {
  if (bar_ == XCB_WINDOW_NONE) return;
  Ntk::remove_fd(xcb_get_file_descriptor(x_.conn()));
  // Out of the bar before it is destroyed, and they with it. (If we crash,
  // the save set does the same.)
  for (const Icon &icon : icons_) {
    xcb_unmap_window(x_.conn(), icon.window);
    xcb_reparent_window(x_.conn(), icon.window, x_.root(), 0, 0);
  }
  const Reply<xcb_get_input_focus_reply_t> done(
      xcb_get_input_focus_reply(x_.conn(), xcb_get_input_focus(x_.conn()), nullptr));
}

void EmbeddedTray::open(xcb_window_t bar, std::uint32_t background) {
  if (!x_.ok() || bar_ != XCB_WINDOW_NONE) return;
  bar_ = bar;
  background_ = background;
  const xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(x_.conn())).data;
  int number = 0;
  for (auto it = xcb_setup_roots_iterator(xcb_get_setup(x_.conn())); it.rem; xcb_screen_next(&it)) {
    if (it.data->root == x_.root()) {
      screen = it.data;
      break;
    }
    ++number;
  }
  selection_ = x_.atom(("_NET_SYSTEM_TRAY_S" + std::to_string(number)).c_str());
  opcode_ = x_.atom("_NET_SYSTEM_TRAY_OPCODE");
  info_ = x_.atom("_XEMBED_INFO");
  xembed_ = x_.atom("_XEMBED");
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_readable, this);

  const Reply<xcb_get_selection_owner_reply_t> other(xcb_get_selection_owner_reply(
      x_.conn(), xcb_get_selection_owner(x_.conn(), selection_), nullptr));
  if (!other || other->owner != XCB_WINDOW_NONE) return;  // another panel has them
  owner_ = xcb_generate_id(x_.conn());
  xcb_create_window(x_.conn(), 0, owner_, x_.root(), -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, 0, nullptr);
  const std::uint32_t horizontal = 0, visual = screen->root_visual;
  xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, owner_,
                      x_.atom("_NET_SYSTEM_TRAY_ORIENTATION"), XCB_ATOM_CARDINAL, 32, 1,
                      &horizontal);
  xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, owner_, x_.atom("_NET_SYSTEM_TRAY_VISUAL"),
                      XCB_ATOM_VISUALID, 32, 1, &visual);
  xcb_set_selection_owner(x_.conn(), owner_, selection_, XCB_CURRENT_TIME);
  // Tells programs that are waiting for a tray.
  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = x_.root();
  message.type = x_.atom("MANAGER");
  message.data.data32[0] = XCB_CURRENT_TIME;
  message.data.data32[1] = selection_;
  message.data.data32[2] = owner_;
  xcb_send_event(x_.conn(), 0, x_.root(), XCB_EVENT_MASK_STRUCTURE_NOTIFY,
                 reinterpret_cast<const char *>(&message));
  xcb_flush(x_.conn());
  drain();
}

int EmbeddedTray::count() const {
  return static_cast<int>(std::ranges::count_if(icons_, &Icon::visible));
}

void EmbeddedTray::on_readable(int, void *self) {
  auto *tray = static_cast<EmbeddedTray *>(self);
  tray->drain();
  if (!tray->x_.ok()) Ntk::remove_fd(xcb_get_file_descriptor(tray->x_.conn()));
}

void EmbeddedTray::drain() {
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) {
    switch (event->response_type & 0x7F) {
      case XCB_CLIENT_MESSAGE: {
        constexpr std::uint32_t kRequestDock = 0;
        const auto &e = *reinterpret_cast<const xcb_client_message_event_t *>(event.get());
        if (e.type == opcode_ && e.format == 32 && e.data.data32[1] == kRequestDock)
          add(e.data.data32[2]);
        break;
      }
      case XCB_DESTROY_NOTIFY:
        remove(reinterpret_cast<const xcb_destroy_notify_event_t *>(event.get())->window);
        break;
      case XCB_REPARENT_NOTIFY: {
        const auto &e = *reinterpret_cast<const xcb_reparent_notify_event_t *>(event.get());
        const auto it = std::ranges::find(icons_, e.window, &Icon::window);
        if (it != icons_.end() && e.parent != it->holder) remove(e.window);
        break;
      }
      case XCB_CONFIGURE_REQUEST: {
        // Icons have the size the bar gives them, whatever they ask for.
        const auto &e = *reinterpret_cast<const xcb_configure_request_event_t *>(event.get());
        const auto it = std::ranges::find(icons_, e.window, &Icon::window);
        if (it != icons_.end()) fit(*it);
        break;
      }
      case XCB_PROPERTY_NOTIFY: {
        const auto &e = *reinterpret_cast<const xcb_property_notify_event_t *>(event.get());
        const auto it = std::ranges::find(icons_, e.window, &Icon::window);
        if (it == icons_.end() || e.atom != info_) break;
        const bool visible = wants_to_be_seen(e.window);
        if (visible == it->visible) break;
        it->visible = visible;
        if (visible) xcb_map_window(x_.conn(), e.window);
        else xcb_unmap_window(x_.conn(), it->holder);
        changed_();
        break;
      }
      default: break;
    }
  }
  xcb_flush(x_.conn());
}

bool EmbeddedTray::wants_to_be_seen(xcb_window_t window) const {
  constexpr std::uint32_t kMapped = 1;
  const auto info = x_.values(window, info_, info_, 2);
  return info.size() < 2 || (info[1] & kMapped) != 0;  // without the property: always
}

void EmbeddedTray::add(xcb_window_t window) {
  if (icons_.size() >= kMaxIcons || window == bar_ || window == x_.root() ||
      std::ranges::find(icons_, window, &Icon::window) != icons_.end())
    return;
  xcb_connection_t *c = x_.conn();
  const xcb_window_t holder = xcb_generate_id(c);
  const std::uint32_t values[] = {background_, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT};
  xcb_create_window(c, XCB_COPY_FROM_PARENT, holder, bar_, 0, 0, 1, 1, 0,
                    XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
                    XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK, values);
  const std::uint32_t mask = XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_change_window_attributes(c, window, XCB_CW_EVENT_MASK, &mask);
  xcb_change_save_set(c, XCB_SET_MODE_INSERT, window);
  xcb_unmap_window(c, window);
  const Reply<xcb_generic_error_t> error(
      xcb_request_check(c, xcb_reparent_window_checked(c, window, holder, 0, 0)));
  if (error) {  // no such window, or one that contains the bar
    xcb_destroy_window(c, holder);
    return;
  }
  const bool visible = wants_to_be_seen(window);
  icons_.push_back({window, holder, visible, 0});

  xcb_client_message_event_t message{};
  constexpr std::uint32_t kEmbeddedNotify = 0;
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = window;
  message.type = xembed_;
  message.data.data32[0] = XCB_CURRENT_TIME;
  message.data.data32[1] = kEmbeddedNotify;
  message.data.data32[3] = holder;
  xcb_send_event(c, 0, window, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&message));
  if (visible) xcb_map_window(c, window);
  changed_();
}

void EmbeddedTray::remove(xcb_window_t window) {
  const auto it = std::ranges::find(icons_, window, &Icon::window);
  if (it == icons_.end()) return;
  xcb_destroy_window(x_.conn(), it->holder);
  icons_.erase(it);
  changed_();
}

void EmbeddedTray::fit(const Icon &icon) const {
  if (icon.size < 1) return;
  const auto size = static_cast<std::uint32_t>(icon.size);
  const std::uint32_t values[] = {0, 0, size, size};
  xcb_configure_window(x_.conn(), icon.window,
                       XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                           XCB_CONFIG_WINDOW_HEIGHT,
                       values);
}

void EmbeddedTray::place(int index, int x, int y, int size) {
  for (Icon &icon : icons_) {
    if (!icon.visible || index-- != 0) continue;
    if (size < 1) {
      xcb_unmap_window(x_.conn(), icon.holder);
    } else {
      const auto side = static_cast<std::uint32_t>(size);
      const std::uint32_t values[] = {static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                                      side, side};
      xcb_configure_window(x_.conn(), icon.holder,
                           XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                               XCB_CONFIG_WINDOW_HEIGHT,
                           values);
      xcb_map_window(x_.conn(), icon.holder);
      if (icon.size != size) {
        icon.size = size;
        fit(icon);
      }
    }
    xcb_flush(x_.conn());
    return;
  }
}

}  // namespace nde
