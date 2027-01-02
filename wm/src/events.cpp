// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Events from the X server.
#include <xcb/randr.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cstdlib>
#include <span>
#include <string_view>
#include <utility>

#include "log.hpp"
#include "wm.hpp"

namespace nexowm {

namespace {

constexpr std::uint8_t kSentEvent = 0x80;  // set by the server on SendEvent
constexpr xcb_timestamp_t kDoubleClickMs = 400;

// _NET_WM_STATE actions.
enum : std::uint32_t { kStateRemove = 0, kStateAdd = 1, kStateToggle = 2 };

// _NET_WM_MOVERESIZE directions, in the order EWMH numbers them.
constexpr unsigned kResizeEdges[] = {kTop | kLeft, kTop, kTop | kRight, kRight,
                                     kBottom | kRight, kBottom, kBottom | kLeft, kLeft};
constexpr std::uint32_t kMoveDirection = 8;
constexpr std::uint32_t kKeySizeDirection = 9, kKeyMoveDirection = 10;
constexpr std::uint32_t kCancelDirection = 11;

template <typename T>
const T &as(const xcb_generic_event_t &e) {
  return reinterpret_cast<const T &>(e);  // xcb's own way: events share their first bytes
}

}  // namespace

Event Wm::next_event() {
  if (!pending_.empty()) {
    Event event = std::move(pending_.front());
    pending_.pop_front();
    return event;
  }
  return Event(xcb_poll_for_event(x_));
}

void Wm::dispatch(const xcb_generic_event_t &event) {
  const std::uint8_t type = event.response_type & ~kSentEvent;
  switch (type) {
    case 0: return;  // an error: a window went away while we were busy with it
    case XCB_BUTTON_PRESS: return on_button_press(as<xcb_button_press_event_t>(event));
    case XCB_BUTTON_RELEASE: return on_button_release(as<xcb_button_release_event_t>(event));
    case XCB_MOTION_NOTIFY: return on_motion(as<xcb_motion_notify_event_t>(event));
    case XCB_KEY_PRESS: return on_key_press(as<xcb_key_press_event_t>(event));
    case XCB_KEY_RELEASE: return on_key_release(as<xcb_key_release_event_t>(event));
    case XCB_GE_GENERIC: return on_raw_input(as<xcb_ge_generic_event_t>(event));
    case XCB_MAP_REQUEST: return on_map_request(as<xcb_map_request_event_t>(event));
    case XCB_UNMAP_NOTIFY: return on_unmap(as<xcb_unmap_notify_event_t>(event));
    case XCB_CONFIGURE_REQUEST:
      return on_configure_request(as<xcb_configure_request_event_t>(event));
    case XCB_PROPERTY_NOTIFY: return on_property(as<xcb_property_notify_event_t>(event));
    case XCB_CLIENT_MESSAGE: return on_client_message(as<xcb_client_message_event_t>(event));
    case XCB_ENTER_NOTIFY: return on_enter(as<xcb_enter_notify_event_t>(event));
    case XCB_FOCUS_IN:
      // Sent before our last change of the focus: no longer true.
      if (static_cast<std::int32_t>(event.full_sequence - focus_sequence_) >= 0)
        on_focus_in(as<xcb_focus_in_event_t>(event));
      return;
    case XCB_DESTROY_NOTIFY: {
      const auto &e = as<xcb_destroy_notify_event_t>(event);
      Client *c = find(e.window);
      if (!c || c->window != e.window) return;
      if (e.event != c->frame) {
        // Reported by the root window: either it went away before it got into
        // its frame, or this is about an older window with the same ID.
        const Reply<xcb_query_tree_reply_t> tree(
            xcb_query_tree_reply(x_, xcb_query_tree(x_, c->window), nullptr));
        if (tree && tree->parent == c->frame) return;
      }
      unmanage(*c, true, true);
      // Its ID may be in use again, and our request to map the old window may
      // have mapped the new one: then no MapRequest tells us about it.
      const Reply<xcb_get_window_attributes_reply_t> next(
          xcb_get_window_attributes_reply(x_, xcb_get_window_attributes(x_, e.window), nullptr));
      if (next && next->map_state != XCB_MAP_STATE_UNMAPPED) manage(e.window, false);
      return;
    }
    case XCB_REPARENT_NOTIFY: {
      // Another program took the window out of its frame (to embed it).
      const auto &e = as<xcb_reparent_notify_event_t>(event);
      Client *c = find(e.window);
      if (c && c->window == e.window && e.event == c->frame && e.parent != c->frame)
        unmanage(*c, true, true);
      return;
    }
    case XCB_LEAVE_NOTIFY: {
      const auto &e = as<xcb_leave_notify_event_t>(event);
      if (Client *c = find(e.event); c && e.event == c->frame) {
        if (c->hover != Button::None) {
          c->hover = Button::None;
          c->needs_redraw = true;
        }
        show_edges(*c, c->frame, kNoEdge);
      }
      return;
    }
    case XCB_EXPOSE: {
      const auto &e = as<xcb_expose_event_t>(event);
      if (e.count != 0) return;
      if (switch_ && e.window == switch_->window) draw_switcher_window();
      else if (menu_ && e.window == menu_->window) draw_menu_window();
      else if (notice_ && e.window == notice_->window) draw_notice_window();
      else if (Client *c = find(e.window)) c->needs_redraw = true;
      return;
    }
    case XCB_CONFIGURE_NOTIFY:
      if (as<xcb_configure_notify_event_t>(event).window == x_.root()) monitors_dirty_ = true;
      return;
    case XCB_MAPPING_NOTIFY: {
      auto copy = as<xcb_mapping_notify_event_t>(event);
      if (copy.request == XCB_MAPPING_POINTER) return;
      keys_.refresh(&copy);
      for (const std::string &w : keys_.bind(config_.keys)) log_line("keys: " + w);
      return;
    }
    case XCB_SELECTION_CLEAR:
      if (as<xcb_selection_clear_event_t>(event).selection == selection_) {
        log_line("another window manager takes over");
        running_ = false;
      }
      return;
    default: break;
  }
  if (has_randr_ && (type == randr_event_ + XCB_RANDR_SCREEN_CHANGE_NOTIFY ||
                     type == randr_event_ + XCB_RANDR_NOTIFY)) {
    monitors_dirty_ = true;
  } else if (fixes_event_ && type == fixes_event_ + XCB_XFIXES_SELECTION_NOTIFY) {
    compositor_changed();
  } else if (has_shape_ && type == shape_event_ + XCB_SHAPE_NOTIFY) {
    const auto &e = as<xcb_shape_notify_event_t>(event);
    Client *c = find(e.affected_window);
    if (c && c->window == e.affected_window && e.shape_kind == XCB_SHAPE_SK_INPUT) update_input_shape(*c);
    if (c && c->window == e.affected_window && e.shape_kind == XCB_SHAPE_SK_BOUNDING) {
      c->shaped = e.shaped != 0;
      update_shape(*c);
    }
  } else {
    on_sync_event(event);
  }
}

void Wm::settle() {
  // One that still draws its last size gets the next one afterwards.
  if (drag_ && drag_->client && drag_->dirty && !(drag_->resize && drag_->client->draw_by)) update_drag();
  if (std::exchange(monitors_dirty_, false)) {
    refresh_monitors();
    layout_all();
    workareas_dirty_ = false;
  }
  if (std::exchange(workareas_dirty_, false)) {
    refresh_workareas();
    layout_all();
  }
  if (std::exchange(lists_dirty_, false)) write_client_lists();
  if (std::exchange(stack_dirty_, false)) restack();
  for (const auto &c : clients_)
    if (c->needs_redraw && c->mapped) draw(*c);
}

void Wm::on_button_press(const xcb_button_press_event_t &e) {
  if (menu_) return press_in_menu(e);
  if (drag_ && drag_->keys) return end_drag();
  if (notice_ && e.event == notice_->window) return close_notice();
  if (drag_) return;
  Client *c = find(e.event);
  if (!c) return;
  const std::uint8_t button = e.detail;

  if (e.event == c->window) {
    const bool super = (keys_.clean(e.state) & keys_.super_mask()) != 0;
    if (super && (button == XCB_BUTTON_INDEX_1 || button == XCB_BUTTON_INDEX_3) &&
        !c->is_furniture()) {
      xcb_allow_events(x_, XCB_ALLOW_ASYNC_POINTER, e.time);
      activate(*c);
      const Rect &f = c->frame_rect;
      const unsigned nearest = (e.root_x < f.x + f.w / 2 ? kLeft : kRight) |
                               (e.root_y < f.y + f.h / 2 ? kTop : kBottom);
      begin_drag(*c, button == XCB_BUTTON_INDEX_3, nearest, e.root_x, e.root_y, button, true);
      return;
    }
    const bool scroll = button > XCB_BUTTON_INDEX_3;
    if (!scroll && c->type != WindowType::Dock && c->type != WindowType::Notification) {
      if (active_ != c) focus(c);
      if (c->type != WindowType::Desktop) raise(*c);
    }
    xcb_allow_events(x_, XCB_ALLOW_REPLAY_POINTER, e.time);
    return;
  }

  // The frame, or the grab area around it.
  if (button == XCB_BUTTON_INDEX_2) return lower(*c);
  if (button == XCB_BUTTON_INDEX_3 && e.event == c->frame && e.event_y < c->extents.top) {
    activate(*c);
    return open_menu(*c, e.root_x, e.root_y);
  }
  if (button != XCB_BUTTON_INDEX_1) return;
  const Button on = e.event == c->frame ? button_at(style_, look_of(*c), e.event_x, e.event_y)
                                        : Button::None;
  if (on != Button::None) {
    c->pressed = c->hover = on;
    click();
    c->needs_redraw = true;
    return;
  }
  activate(*c);
  if (const unsigned edges = edges_at(*c, e.root_x, e.root_y); edges != kNoEdge)
    return begin_drag(*c, true, edges, e.root_x, e.root_y, button, true);
  if (last_click_window_ == c->window && e.time - last_click_time_ < kDoubleClickMs) {
    last_click_window_ = XCB_WINDOW_NONE;
    return set_maximized(*c, !c->maximized(), !c->maximized());
  }
  last_click_window_ = c->window;
  last_click_time_ = e.time;
  begin_drag(*c, false, kNoEdge, e.root_x, e.root_y, button, true);
}

void Wm::on_button_release(const xcb_button_release_event_t &e) {
  if (menu_) return release_in_menu(e);
  if (drag_ && drag_->keys) return;
  if (drag_) {
    if (drag_->button != 0 && drag_->button != e.detail) return;
    if (drag_->x != e.root_x || drag_->y != e.root_y) {
      drag_->x = e.root_x;
      drag_->y = e.root_y;
      drag_->dirty = true;
    }
    return end_drag();
  }
  Client *c = find(e.event);
  if (!c || c->pressed == Button::None || e.detail != XCB_BUTTON_INDEX_1) return;
  const Button pressed = std::exchange(c->pressed, Button::None);
  c->needs_redraw = true;
  if (button_at(style_, look_of(*c), e.event_x, e.event_y) != pressed) return;
  switch (pressed) {
    case Button::Close: return close(*c);
    case Button::Minimize:
      c->hover = Button::None;
      return set_minimized(*c, true);
    case Button::Maximize: return set_maximized(*c, !c->maximized(), !c->maximized());
    case Button::None: return;
  }
}

void Wm::on_motion(const xcb_motion_notify_event_t &e) {
  if (menu_) return point_in_menu(e.root_x, e.root_y);
  if (drag_ && drag_->keys) return;
  if (drag_) {
    // Applied in settle(): only the last position of a batch matters.
    drag_->x = e.root_x;
    drag_->y = e.root_y;
    drag_->dirty = true;
    if (drag_->shake && drag_->client && drag_->shake->moved(e.root_x, e.root_y, e.time)) shaken(*drag_->client);
    return;
  }
  Client *c = find(e.event);
  if (!c) return;
  const Button hover = e.event == c->frame ? button_at(style_, look_of(*c), e.event_x, e.event_y)
                                           : Button::None;
  if (hover != c->hover) {
    c->hover = hover;
    c->needs_redraw = true;
  }
  const unsigned edges = hover == Button::None ? edges_at(*c, e.root_x, e.root_y)
                                               : static_cast<unsigned>(kNoEdge);
  show_edges(*c, e.event, edges);
}

void Wm::on_key_press(const xcb_key_press_event_t &e) {
  expected_key_ = 0;
  if (menu_) return key_in_menu(e);
  if (drag_ && drag_->keys) return key_in_drag(e);
  const Binding *binding = keys_.find(e.detail, e.state);
  const int step = !binding                                    ? 0
                   : binding->action == "switch-windows"       ? 1
                   : binding->action == "switch-windows-back" ? -1
                                                               : 0;
  if (switch_) {
    if (step != 0) return step_switch(step);
    switch (keys_.keysym(e.detail)) {
      case XKB_KEY_Escape: return end_switch(false);
      case XKB_KEY_Down: return step_switch(1);
      case XKB_KEY_Up: return step_switch(-1);
      default: return;
    }
  }
  if (!binding || drag_) return;
  if (step != 0) return begin_switch(*binding, step);
  // The keyboard repeats a key that is held, which would start a program over and
  // over. Only keys alone go on, such as those for the volume.
  constexpr std::uint16_t kWith = XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4;
  // It says so with a release and a press at once. A finger is slower, and raw events tell of it.
  constexpr xcb_timestamp_t kAtOnce = 5;  // milliseconds
  const bool repeated = released_key_ == e.detail && e.time - released_at_ <= kAtOnce;
  if (repeated && (e.state & kWith) != 0) return;
  run_action(std::string(binding->action));  // a copy: "reload" replaces the bindings
}

// Raw events tell about keys whoever gets them. A grab of Super would take
// the combinations with it from all other programs.
void Wm::watch_super() {
  if (!x_.has_extension(&xcb_input_id)) return;
  constexpr std::uint16_t kMajor = 2, kMinor = 2;
  const Reply<xcb_input_xi_query_version_reply_t> version(xcb_input_xi_query_version_reply(
      x_, xcb_input_xi_query_version(x_, kMajor, kMinor), nullptr));
  if (!version || version->major_version < kMajor) return;
  struct {
    xcb_input_event_mask_t head;
    std::uint32_t mask;
  } request{{XCB_INPUT_DEVICE_ALL_MASTER, 1},
            XCB_INPUT_XI_EVENT_MASK_RAW_KEY_PRESS | XCB_INPUT_XI_EVENT_MASK_RAW_KEY_RELEASE |
                XCB_INPUT_XI_EVENT_MASK_RAW_BUTTON_PRESS};
  xcb_input_xi_select_events(x_, x_.root(), 1, &request.head);
  input_opcode_ = xcb_get_extension_data(x_, &xcb_input_id)->major_opcode;
}

void Wm::on_raw_input(const xcb_ge_generic_event_t &event) {
  if (input_opcode_ == 0 || event.extension != input_opcode_) return;
  // Key and button events have the same layout.
  const std::uint32_t code = reinterpret_cast<const xcb_input_raw_key_press_event_t &>(event).detail;
  if (event.event_type == XCB_INPUT_RAW_KEY_RELEASE) {
    if (std::exchange(super_down_, 0) != code || code == 0 || drag_ || switch_ || menu_) return;
    const auto it = config_.keys.find(kSuperAlone);
    if (it != config_.keys.end()) run_action(std::string(it->second));
    return;
  }
  if (event.event_type == XCB_INPUT_RAW_KEY_PRESS) released_key_ = 0;
  const xcb_keysym_t key = event.event_type == XCB_INPUT_RAW_KEY_PRESS
                               ? keys_.keysym(static_cast<xcb_keycode_t>(code))
                               : XCB_NO_SYMBOL;
  if (event.event_type == XCB_INPUT_RAW_KEY_PRESS && !menu_ && !drag_ && !switch_) expect_key(static_cast<xcb_keycode_t>(code));
  super_down_ = key == XKB_KEY_Super_L || key == XKB_KEY_Super_R ? code : 0;
}

namespace {
// Pictures of a menu are wanted while it is open. Other actions would come in its way.
constexpr std::string_view kPictures = "exec:nexo-screenshot";
}  // namespace

// While a program has a menu open, all keys are its own, and our grabs don't work. The press
// itself is in the queue already if we get it; what we send to ourselves comes after it.
void Wm::expect_key(xcb_keycode_t code) {
  if (!keys_.has_action(code, kPictures)) return;
  expected_key_ = code;
  xcb_client_message_event_t e{};
  e.response_type = XCB_CLIENT_MESSAGE;
  e.format = 32;
  e.window = support_;
  e.type = x_.atoms()._NEXOWM_KEY_PASSED;
  xcb_send_event(x_, 0, support_, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&e));
}

void Wm::take_missed_key() {
  const xcb_keycode_t code = std::exchange(expected_key_, 0);
  if (code == 0 || !only_a_menu_has_the_keys()) return;
  const Reply<xcb_query_pointer_reply_t> pointer(xcb_query_pointer_reply(x_, xcb_query_pointer(x_, x_.root()), nullptr));
  const Binding *binding = pointer ? keys_.find(code, pointer->mask) : nullptr;
  if (binding && binding->action.starts_with(kPictures)) run_action(std::string(binding->action));
}

// Not a locked screen, which would be a way around the lock, and not a game or a virtual
// machine, where the key is meant for what is in there. When in doubt, no.
bool Wm::only_a_menu_has_the_keys() {
  const Reply<xcb_get_selection_owner_reply_t> lock(
      xcb_get_selection_owner_reply(x_, xcb_get_selection_owner(x_, lock_), nullptr));
  if (!lock || lock->owner != XCB_WINDOW_NONE) return false;
  const Reply<xcb_query_tree_reply_t> tree(xcb_query_tree_reply(x_, xcb_query_tree(x_, x_.root()), nullptr));
  if (!tree) return false;
  constexpr int kLeast = 16;  // smaller ones are helpers that nobody sees
  bool menu = false;
  const std::span all(xcb_query_tree_children(tree.get()), static_cast<std::size_t>(xcb_query_tree_children_length(tree.get())));
  for (const xcb_window_t w : all) {
    if (find(w) || (notice_ && notice_->window == w)) continue;  // ours
    const auto how = xcb_get_window_attributes(x_, w);
    const auto where = xcb_get_geometry(x_, w);
    const Reply<xcb_get_window_attributes_reply_t> attributes(xcb_get_window_attributes_reply(x_, how, nullptr));
    const Reply<xcb_get_geometry_reply_t> place(xcb_get_geometry_reply(x_, where, nullptr));
    if (!attributes || !place || !attributes->override_redirect || attributes->map_state != XCB_MAP_STATE_VIEWABLE ||
        attributes->_class != XCB_WINDOW_CLASS_INPUT_OUTPUT)
      continue;
    const Rect r{place->x, place->y, place->width, place->height};
    if (std::ranges::any_of(monitors_, [&r](const Rect &m) { return overlap_area(r, m) == m.w * m.h; })) return false;
    menu = menu || (r.w >= kLeast && r.h >= kLeast);
  }
  return menu;
}

void Wm::on_key_release(const xcb_key_release_event_t &e) {
  released_key_ = e.detail;
  released_at_ = e.time;
  if (!switch_) return;
  const Reply<xcb_query_pointer_reply_t> pointer(
      xcb_query_pointer_reply(x_, xcb_query_pointer(x_, x_.root()), nullptr));
  if (!pointer || (pointer->mask & switch_->modifiers) == 0) end_switch(true);
}

void Wm::on_map_request(const xcb_map_request_event_t &e) {
  Client *c = find(e.window);
  if (!c) return manage(e.window, false);
  if (c->window != e.window) return;
  // A minimized window's program wants it back (ICCCM 4.1.4).
  if (!c->mapped) activate(*c);
}

void Wm::on_unmap(const xcb_unmap_notify_event_t &e) {
  Client *c = find(e.window);
  if (!c || c->window != e.window) return;
  // Either the window itself was unmapped inside its frame, or its program
  // sent the event ICCCM 4.1.4 asks for (which also reaches hidden windows).
  const bool sent = (e.response_type & kSentEvent) != 0;
  if (e.event == c->frame || (sent && e.event == x_.root())) unmanage(*c, false, true);
}

void Wm::on_configure_request(const xcb_configure_request_event_t &e) {
  Client *c = find(e.window);
  if (!c) {
    // Not ours (yet): exactly as asked.
    std::uint32_t values[7];
    std::size_t n = 0;
    const std::uint16_t mask = e.value_mask;
    if (mask & XCB_CONFIG_WINDOW_X) values[n++] = static_cast<std::uint32_t>(e.x);
    if (mask & XCB_CONFIG_WINDOW_Y) values[n++] = static_cast<std::uint32_t>(e.y);
    if (mask & XCB_CONFIG_WINDOW_WIDTH) values[n++] = e.width;
    if (mask & XCB_CONFIG_WINDOW_HEIGHT) values[n++] = e.height;
    if (mask & XCB_CONFIG_WINDOW_BORDER_WIDTH) values[n++] = e.border_width;
    if (mask & XCB_CONFIG_WINDOW_SIBLING) values[n++] = e.sibling;
    if (mask & XCB_CONFIG_WINDOW_STACK_MODE) values[n++] = e.stack_mode;
    xcb_configure_window(x_, e.window, mask, values);
    return;
  }
  if (c->window != e.window) return;
  const bool dragged = drag_ && drag_->client == c;
  if (!dragged && c->is_floating()) {
    Rect wanted = apply_gravity(c->floating, c->gravity, extents_for(*c), -1);
    if (e.value_mask & XCB_CONFIG_WINDOW_X) wanted.x = e.x;
    if (e.value_mask & XCB_CONFIG_WINDOW_Y) wanted.y = e.y;
    if (e.value_mask & XCB_CONFIG_WINDOW_WIDTH) wanted.w = e.width;
    if (e.value_mask & XCB_CONFIG_WINDOW_HEIGHT) wanted.h = e.height;
    const Size size = constrain({wanted.w, wanted.h}, c->limits);
    wanted.w = size.w;
    wanted.h = size.h;
    c->floating = apply_gravity(wanted, c->gravity, extents_for(*c), 1);
  }
  layout(*c);  // also answers a request that changed nothing (ICCCM 4.1.5)
}

void Wm::on_property(const xcb_property_notify_event_t &e) {
  Client *c = find(e.window);
  if (!c) {
    if (e.window == x_.root() && e.atom == XCB_ATOM_RESOURCE_MANAGER) {
      load_cursors();
      if (detect_scale() != style_.scale) apply_config();
    }
    if (e.window == x_.root() && e.atom == x_.atoms()._NEXO_THEME) apply_config();
    return;
  }
  const Atoms &a = x_.atoms();
  if (e.atom == a._NET_WM_NAME || e.atom == XCB_ATOM_WM_NAME) {
    read_title(*c);
  } else if (e.atom == a._NET_WM_ICON) {
    read_icon(*c);
  } else if (e.atom == a.WM_PROTOCOLS || e.atom == a._NET_WM_SYNC_REQUEST_COUNTER) {
    read_protocols(*c);
  } else if (e.atom == XCB_ATOM_WM_NORMAL_HINTS) {
    const bool resizable = c->resizable();
    read_size_hints(*c);
    if (c->resizable() != resizable) {
      c->needs_redraw = true;
      write_state(*c);
      layout(*c);
    }
  } else if (e.atom == XCB_ATOM_WM_HINTS) {
    const bool urgent = c->urgent;
    read_wm_hints(*c);
    if (c->urgent != urgent) write_state(*c);
  } else if (e.atom == XCB_ATOM_WM_TRANSIENT_FOR) {
    read_transient(*c);
  } else if (e.atom == a._NET_WM_STRUT || e.atom == a._NET_WM_STRUT_PARTIAL) {
    read_strut(*c);
  } else if (e.atom == a._MOTIF_WM_HINTS || e.atom == a._NET_WM_WINDOW_TYPE) {
    read_type(*c);
    read_motif_hints(*c);
    layout(*c);
    stack_dirty_ = true;
  } else if (e.atom == a._NEXO_LOOK) {
    read_look(*c);
    write_look(*c);
  } else if (e.atom == a._NEXO_IN_FRONT) {
    c->in_front = !x_.cardinals(c->window, a._NEXO_IN_FRONT, XCB_ATOM_CARDINAL, 1).empty();
    stack_dirty_ = true;
  } else if (e.atom == a._NET_WM_WINDOW_OPACITY) {
    pass_opacity(*c);
  } else if (e.atom == a._GTK_FRAME_EXTENTS) {
    read_csd(*c);
    if (has_shape_) update_input_shape(*c);
    if (!c->is_floating()) layout(*c);
  }
}

void Wm::on_client_message(const xcb_client_message_event_t &e) {
  if (e.format != 32) return;
  const Atoms &a = x_.atoms();
  const std::uint32_t *data = e.data.data32;

  if (e.type == a._NET_CURRENT_DESKTOP) return switch_workspace(data[0]);
  if (e.type == a._NET_NUMBER_OF_DESKTOPS) return set_workspace_count(data[0]);
  if (e.type == a._NEXOWM_KEY_PASSED) return take_missed_key();
  if (e.type == a._NEXO_RELOAD) return reload();  // the settings program has changed the file
  if (e.type == a._NET_SHOWING_DESKTOP) return set_showing_desktop(data[0] != 0);
  if (e.type == a._NET_REQUEST_FRAME_EXTENTS) {
    // Asked before the window is mapped: tell what an ordinary one gets.
    Client guess;
    guess.window = e.window;
    if (const Client *known = find(e.window)) {
      write_extents(*known);
      return;
    }
    read_type(guess);
    read_motif_hints(guess);
    guess.extents = extents_for(guess);
    write_extents(guess);
    return;
  }

  if (e.type == a.WM_PROTOCOLS && data[0] == a._NET_WM_PING) {  // sent back to the root window
    if (Client *alive = find(data[2])) on_answer(*alive);
    return;
  }

  Client *c = find(e.window);
  if (!c || c->window != e.window) return;
  if (e.type == a._NET_ACTIVE_WINDOW) {
    constexpr std::uint32_t kFromPager = 2;
    const auto busy = active_ ? user_time(*active_) : std::nullopt;
    const bool newer =
        data[1] != 0 && (!busy || static_cast<std::int32_t>(data[1] - *busy) >= 0);
    const bool related = active_ && top_parent(active_) == top_parent(c);
    if (data[0] == kFromPager || newer || related || !active_) return activate(*c);
    // Programs don't take the focus from the user; they may ask for it.
    c->urgent = true;
    c->needs_redraw = true;
    write_state(*c);
  } else if (e.type == a._GTK_SHOW_WINDOW_MENU) {  // from a title bar that the program draws itself
    open_menu(*c, static_cast<std::int32_t>(data[1]), static_cast<std::int32_t>(data[2]));
  } else if (e.type == a._NET_CLOSE_WINDOW) {
    close(*c);
  } else if (e.type == a.WM_CHANGE_STATE) {
    if (data[0] == kIconicState) set_minimized(*c, true);
  } else if (e.type == a._NET_WM_DESKTOP) {
    move_to_workspace(*c, data[0]);
  } else if (e.type == a._NET_WM_STATE) {
    on_state_message(*c, data);
  } else if (e.type == a._NET_WM_MOVERESIZE) {
    on_moveresize_message(*c, data);
  } else if (e.type == a._NET_MOVERESIZE_WINDOW && c->is_floating()) {
    // The low byte is the gravity, the next bits say which values are given.
    enum : std::uint32_t { kHasX = 1U << 8, kHasY = 1U << 9, kHasW = 1U << 10, kHasH = 1U << 11 };
    const int gravity = (data[0] & 0xFF) != 0 ? static_cast<int>(data[0] & 0xFF) : c->gravity;
    const Extents extents = extents_for(*c);
    Rect r = apply_gravity(c->floating, gravity, extents, -1);
    if (data[0] & kHasX) r.x = static_cast<std::int32_t>(data[1]);
    if (data[0] & kHasY) r.y = static_cast<std::int32_t>(data[2]);
    if (data[0] & kHasW) r.w = static_cast<std::int32_t>(data[3]);
    if (data[0] & kHasH) r.h = static_cast<std::int32_t>(data[4]);
    r = clamp_to_protocol(r);
    const Size size = constrain({r.w, r.h}, c->limits);
    r.w = size.w;
    r.h = size.h;
    c->floating = apply_gravity(r, gravity, extents, 1);
    layout(*c);
  }
}

void Wm::on_state_message(Client &c, const std::uint32_t *data) {
  const Atoms &a = x_.atoms();
  const auto wanted = [&](bool now) {
    return data[0] == kStateToggle ? !now : data[0] == kStateAdd;
  };
  bool horz = c.max_horz, vert = c.max_vert;
  // Up to two states change with one message, such as both ways of maximizing.
  for (const xcb_atom_t state : {data[1], data[2]}) {
    if (state == XCB_ATOM_NONE) continue;
    if (state == a._NET_WM_STATE_MAXIMIZED_HORZ) horz = wanted(horz);
    else if (state == a._NET_WM_STATE_MAXIMIZED_VERT) vert = wanted(vert);
    else if (state == a._NET_WM_STATE_FULLSCREEN) set_fullscreen(c, wanted(c.fullscreen));
    else if (state == a._NET_WM_STATE_ABOVE) c.above = wanted(c.above);
    else if (state == a._NET_WM_STATE_BELOW) c.below = wanted(c.below);
    else if (state == a._NET_WM_STATE_MODAL) c.modal = wanted(c.modal);
    else if (state == a._NET_WM_STATE_SKIP_TASKBAR) c.skip_taskbar = wanted(c.skip_taskbar);
    else if (state == a._NET_WM_STATE_SKIP_PAGER) c.skip_pager = wanted(c.skip_pager);
    else if (state == a._NET_WM_STATE_DEMANDS_ATTENTION)
      c.urgent = active_ != &c && wanted(c.urgent);
    else if (state == a._NET_WM_STATE_STICKY)
      move_to_workspace(c, wanted(c.workspace == kAllWorkspaces) ? kAllWorkspaces : workspace_);
  }
  if (horz != c.max_horz || vert != c.max_vert) set_maximized(c, horz, vert);
  c.needs_redraw = true;
  stack_dirty_ = true;
  write_state(c);
}

void Wm::on_moveresize_message(Client &c, const std::uint32_t *data) {
  const int x = static_cast<std::int32_t>(data[0]), y = static_cast<std::int32_t>(data[1]);
  const std::uint32_t direction = data[2];
  const auto button = static_cast<std::uint8_t>(std::min<std::uint32_t>(data[3], 0xFF));
  if (direction == kCancelDirection) {
    if (drag_ && drag_->client == &c) end_drag();
  } else if (direction == kMoveDirection) {
    begin_drag(c, false, kNoEdge, x, y, button, false);
  } else if (direction == kKeyMoveDirection || direction == kKeySizeDirection) {
    begin_key_drag(c, direction == kKeySizeDirection);
  } else if (direction < std::size(kResizeEdges)) {
    begin_drag(c, true, kResizeEdges[direction], x, y, button, false);
  }
}

void Wm::on_focus_in(const xcb_focus_in_event_t &e) {
  if (e.mode == XCB_NOTIFY_MODE_GRAB || e.mode == XCB_NOTIFY_MODE_UNGRAB) return;
  if (e.event == x_.root()) {
    // The focused window vanished and the focus fell back to the root window.
    if (e.detail == XCB_NOTIFY_DETAIL_NONE || e.detail == XCB_NOTIFY_DETAIL_POINTER_ROOT)
      focus_best();
    return;
  }
  if (e.detail == XCB_NOTIFY_DETAIL_POINTER) return;
  Client *c = find(e.event);
  if (!c || c == active_ || c->window != e.event) return;
  // A program moved the focus between its windows, or a window that sets its
  // own focus did so. Only the bookkeeping is left to do.
  Client *previous = std::exchange(active_, c);
  std::erase(recent_, c);
  recent_.insert(recent_.begin(), c);
  x_.set_cardinals(x_.root(), x_.atoms()._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, {c->window});
  for (Client *changed : {previous, c}) {
    if (!changed) continue;
    changed->needs_redraw = true;
    write_state(*changed);
  }
  stack_dirty_ = true;
}

void Wm::on_enter(const xcb_enter_notify_event_t &e) {
  if (config_.focus != FocusMode::Sloppy || drag_ || switch_ || menu_) return;
  if (e.mode != XCB_NOTIFY_MODE_NORMAL || e.detail == XCB_NOTIFY_DETAIL_INFERIOR) return;
  Client *c = find(e.event);
  if (c && c != active_ && !c->is_furniture()) focus(c);
}

}  // namespace nexowm
