// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Moving and resizing windows with the pointer or the arrow keys.
#include <xcb/shape.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cstdlib>

#include "wm.hpp"

namespace nexowm {

namespace {

constexpr double kDragThreshold = 4;  // movement below this is still a click
constexpr double kDropEdge = 3;       // how close to a screen edge tiles a window
constexpr double kOutlineWidth = 3;
constexpr double kKeyStep = 10;       // of an arrow key
constexpr double kShakeDistance = 40;  // between two changes of the direction
constexpr double kFrameTopGrab = 4;   // the strip of the title bar that resizes

const char *cursor_name(unsigned edges) {
  switch (edges) {
    case kLeft: return "left_side";
    case kRight: return "right_side";
    case kTop: return "top_side";
    case kBottom: return "bottom_side";
    case kTop | kLeft: return "top_left_corner";
    case kTop | kRight: return "top_right_corner";
    case kBottom | kLeft: return "bottom_left_corner";
    case kBottom | kRight: return "bottom_right_corner";
    default: return "left_ptr";
  }
}

}  // namespace

void Wm::set_cursor(xcb_window_t w, unsigned edges) {
  if (!cursor_context_) return;
  auto [it, added] = cursors_.try_emplace(edges, XCB_CURSOR_NONE);
  if (added) it->second = xcb_cursor_load_cursor(cursor_context_, cursor_name(edges));
  xcb_change_window_attributes(x_, w, XCB_CW_CURSOR, &it->second);
}

// Only on the window under the pointer: a program's window without a cursor of
// its own shows the frame's, which nothing would take back when the pointer
// comes there from the handle.
void Wm::show_edges(Client &c, xcb_window_t on, unsigned edges) {
  if (edges == c.cursor_edges && (edges == kNoEdge || on == c.cursor_on)) return;
  if (c.cursor_edges != kNoEdge && c.cursor_on != on) set_cursor(c.cursor_on, kNoEdge);
  c.cursor_edges = edges;
  c.cursor_on = on;
  set_cursor(on, edges);
}

void Wm::load_cursors() {
  for (const auto &[edges, cursor] : cursors_) xcb_free_cursor(x_, cursor);  // windows keep theirs
  cursors_.clear();
  if (cursor_context_) xcb_cursor_context_free(cursor_context_);
  if (xcb_cursor_context_new(x_, x_.screen(), &cursor_context_) < 0) cursor_context_ = nullptr;
  set_cursor(x_.root(), kNoEdge);
  for (const auto &c : clients_) {
    if (c->cursor_edges == kNoEdge) continue;  // it has the root window's
    set_cursor(c->cursor_on, c->cursor_edges);
  }
}

unsigned Wm::edges_at(const Client &c, int x, int y) const {
  if (!c.is_floating() || !c.resizable() || !c.decorated()) return kNoEdge;
  const Rect &f = c.frame_rect;
  const int side = style_.border, corner = style_.corner;
  unsigned edges = kNoEdge;
  if (x < f.x + side) edges |= kLeft;
  else if (x >= f.right() - side) edges |= kRight;
  if (y < f.y + style_.px(kFrameTopGrab)) edges |= kTop;
  else if (y >= f.bottom() - side) edges |= kBottom;
  if (edges == kNoEdge) return edges;
  // Near a corner both edges move.
  if (!(edges & (kLeft | kRight))) {
    if (x < f.x + corner) edges |= kLeft;
    else if (x >= f.right() - corner) edges |= kRight;
  }
  if (!(edges & (kTop | kBottom))) {
    if (y < f.y + corner) edges |= kTop;
    else if (y >= f.bottom() - corner) edges |= kBottom;
  }
  return edges;
}

bool Wm::grab_pointer(bool with_button) {
  const Reply<xcb_grab_pointer_reply_t> grab(xcb_grab_pointer_reply(
      x_,
      xcb_grab_pointer(x_, 0, x_.root(), kDragEvents, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC,
                       XCB_WINDOW_NONE, XCB_CURSOR_NONE, XCB_CURRENT_TIME),
      nullptr));
  if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS) return false;
  if (!with_button) return true;
  // The button may have been released before the grab; nobody would tell us.
  constexpr std::uint16_t kAnyButton = XCB_BUTTON_MASK_1 | XCB_BUTTON_MASK_2 | XCB_BUTTON_MASK_3;
  const Reply<xcb_query_pointer_reply_t> pointer(
      xcb_query_pointer_reply(x_, xcb_query_pointer(x_, x_.root()), nullptr));
  if (pointer && (pointer->mask & kAnyButton)) return true;
  xcb_ungrab_pointer(x_, XCB_CURRENT_TIME);
  return false;
}

void Wm::begin_drag(Client &c, bool resize, unsigned edges, int x, int y, std::uint8_t button,
                    bool pointer_held) {
  if (drag_ || switch_ || menu_ || c.is_furniture() || c.fullscreen) return;
  if (resize && !c.resizable()) return;

  if (!pointer_held && !grab_pointer(true)) return;

  if (resize && !c.is_floating()) {
    c.floating = c.client_rect;
    c.max_horz = c.max_vert = false;
    c.tile = Tile::None;
    layout(c);
    write_state(c);
  }
  Drag drag;
  drag.client = &c;
  drag.resize = resize;
  drag.edges = edges;
  drag.button = button;
  drag.start_x = drag.x = x;
  drag.start_y = drag.y = y;
  drag.start_frame = c.frame_rect;
  if (!resize && config_.shaking != Shaking::Off) drag.shake.emplace(config_.shake_turns, style_.px(kShakeDistance));
  c.draws_late = false;
  drag_ = drag;
}

void Wm::begin_key_drag(Client &c, bool resize) {
  if (drag_ || switch_ || menu_ || c.is_furniture() || c.fullscreen || !c.mapped) return;
  if (resize && !c.resizable()) return;
  if (!grab_pointer(false)) return;
  if (!grab_keyboard()) {
    xcb_ungrab_pointer(x_, XCB_CURRENT_TIME);
    return;
  }
  Drag drag;
  drag.client = &c;
  drag.keys = drag.moved = true;
  drag.resize = resize;
  drag.edges = kRight | kBottom;
  drag.max_horz = c.max_horz;
  drag.max_vert = c.max_vert;
  drag.tile = c.tile;
  drag.floating = c.floating;
  if (!c.is_floating()) {
    // From where it is now, frame included.
    c.max_horz = c.max_vert = false;
    c.tile = Tile::None;
    c.floating = shrink(c.frame_rect, extents_for(c));
    layout(c);
    write_state(c);
  }
  drag.start_frame = c.frame_rect;
  c.draws_late = false;
  drag_ = drag;
  show_outline(c.frame_rect);
}

void Wm::key_in_drag(const xcb_key_press_event_t &e) {
  Drag &d = *drag_;
  Client &c = *d.client;
  const bool fine = (e.state & XCB_MOD_MASK_CONTROL) != 0;
  const auto step = [&](int increment) {
    // A terminal grows by whole letters: less than one would do nothing.
    return std::max(fine ? 1 : style_.px(kKeyStep), d.resize ? increment : 1);
  };
  const int dx = step(c.limits.increment.w), dy = step(c.limits.increment.h);
  switch (keys_.keysym(e.detail)) {
    case XKB_KEY_Left: d.x -= dx; break;
    case XKB_KEY_Right: d.x += dx; break;
    case XKB_KEY_Up: d.y -= dy; break;
    case XKB_KEY_Down: d.y += dy; break;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
    case XKB_KEY_space: return end_drag();
    case XKB_KEY_Escape: {
      const Drag before = d;
      d.dirty = false;
      end_drag();
      c.max_horz = before.max_horz;
      c.max_vert = before.max_vert;
      c.tile = before.tile;
      c.floating = before.floating;
      layout(c);
      write_state(c);
      return;
    }
    default: return;
  }
  d.dirty = true;
}

void Wm::key_move() {
  Drag &d = *drag_;
  Client &c = *d.client;
  Rect frame = d.start_frame;
  frame.x += d.x - d.start_x;
  frame.y += d.y - d.start_y;
  // The title bar stays where the pointer can reach it, unless it was elsewhere before.
  const auto reachable = [&](const Rect &r) {
    return std::ranges::any_of(workareas_, [&](const Rect &area) {
      const int seen = std::min(r.right(), area.right()) - std::max(r.x, area.x);
      return seen >= std::min(r.w, style_.corner) && r.y >= area.y && r.y + std::max(1, c.extents.top) <= area.bottom();
    });
  };
  if (reachable(c.frame_rect) && !reachable(frame)) {
    d.x = d.start_x + c.frame_rect.x - d.start_frame.x;
    d.y = d.start_y + c.frame_rect.y - d.start_frame.y;
    return;
  }
  c.floating = shrink(frame, c.extents);
  layout(c);
}

void Wm::key_resize() {
  Drag &d = *drag_;
  drag_resize();
  // At its smallest or largest: what is too much doesn't have to be taken back.
  const Rect start = shrink(d.start_frame, d.client->extents);
  d.x = d.start_x + d.client->floating.w - start.w;
  d.y = d.start_y + d.client->floating.h - start.h;
}

void Wm::update_drag() {
  Drag &d = *drag_;
  d.dirty = false;
  if (d.keys) {
    if (d.resize) key_resize();
    else key_move();
    return show_outline(d.client->frame_rect);
  }
  if (!d.moved) {
    const int threshold = style_.px(kDragThreshold);
    if (std::abs(d.x - d.start_x) < threshold && std::abs(d.y - d.start_y) < threshold) return;
    d.moved = true;
  }
  if (d.resize) drag_resize();
  else drag_move();
}

void Wm::drag_move() {
  Drag &d = *drag_;
  Client &c = *d.client;
  if (!c.is_floating()) {
    // Pulling a tiled window off gives it its own size back, with the pointer
    // at the same relative place of the title bar.
    const Rect old = c.frame_rect;
    c.max_horz = c.max_vert = false;
    c.tile = Tile::None;
    Rect frame = grow(c.floating, extents_for(c));
    frame.x = d.start_x - static_cast<int>(std::int64_t{d.start_x - old.x} * frame.w /
                                           std::max(1, old.w));
    frame.y = old.y;
    d.start_frame = frame;
    c.floating = shrink(frame, extents_for(c));
    layout(c);
    write_state(c);
  }

  Rect frame = d.start_frame;
  frame.x += d.x - d.start_x;
  frame.y += d.y - d.start_y;

  const std::size_t monitor = monitor_for({d.x, d.y, 1, 1}, monitors_);
  d.zone = c.resizable() ? drop_zone(d.x, d.y, monitors_[monitor], style_.px(kDropEdge))
                         : DropZone{};
  if (d.zone == DropZone{}) {
    show_outline(std::nullopt);
    if (config_.snap_distance > 0) {
      std::vector<Rect> others;
      for (const auto &other : clients_)
        if (other.get() != &c && other->mapped && !other->is_furniture())
          others.push_back(other->frame_rect);
      frame = snap_move(frame, workareas_[monitor], others, style_.px(config_.snap_distance));
    }
  } else {
    show_outline(tile_rect(d.zone.tile, workareas_[monitor]));
  }
  drag_to(c, shrink(frame, c.extents));
}

// The others go away; when they have all been brought by a shake before, they
// come back.
void Wm::shaken(Client &c) {
  std::vector<Client *> back;
  for (Client *other : shaken_off_)
    if (other->minimized) back.push_back(other);
  shaken_off_.clear();
  if (!back.empty()) {
    for (Client *other : back) set_minimized(*other, false);
    stack_dirty_ = true;
    return focus(&c);
  }
  const std::size_t monitor = monitor_for(c.frame_rect, monitors_);
  for (const auto &other : clients_) {
    if (other.get() == &c || !other->mapped || other->minimized || other->is_furniture()) continue;
    // Its own dialogs stay with it, and so does the window that it is a dialog of.
    if (find(other->transient_for) == &c || find(c.transient_for) == other.get()) continue;
    if (config_.shaking == Shaking::Monitor && monitor_for(other->frame_rect, monitors_) != monitor) continue;
    shaken_off_.push_back(other.get());
  }
  for (Client *other : shaken_off_) set_minimized(*other, true);
}

// Puts the window there, or only its outline until the mouse lets go.
void Wm::drag_to(Client &c, const Rect &floating) {
  if (config_.moving == Moving::Outline && !drag_->keys) {
    drag_->goal = floating;
    if (drag_->zone == DropZone{}) show_outline(grow(floating, c.extents));
    return;
  }
  c.floating = floating;
  layout(c);
}

void Wm::drag_resize() {
  Drag &d = *drag_;
  Client &c = *d.client;
  const int dx = d.x - d.start_x, dy = d.y - d.start_y;
  const Rect start = shrink(d.start_frame, c.extents);
  Size size{start.w, start.h};
  if (d.edges & kLeft) size.w -= dx;
  if (d.edges & kRight) size.w += dx;
  if (d.edges & kTop) size.h -= dy;
  if (d.edges & kBottom) size.h += dy;
  size = constrain(size, c.limits);
  // The edges opposite to the grabbed ones stay.
  Rect r{start.x, start.y, size.w, size.h};
  if (d.edges & kLeft) r.x = start.right() - size.w;
  if (d.edges & kTop) r.y = start.bottom() - size.h;
  if (config_.moving == Moving::Outline && !d.keys) return drag_to(c, r);
  if (r == c.floating) return;
  if (r.w != c.client_rect.w || r.h != c.client_rect.h) ask_for_drawing(c);
  c.floating = r;
  layout(c);
}

void Wm::end_drag() {
  if (!drag_) return;
  if (drag_->client && drag_->dirty) update_drag();
  const Drag d = *drag_;
  drag_.reset();
  show_outline(std::nullopt);
  xcb_ungrab_pointer(x_, XCB_CURRENT_TIME);
  if (d.keys) xcb_ungrab_keyboard(x_, XCB_CURRENT_TIME);
  if (!d.client || !d.moved) return;
  if (d.goal) {
    d.client->floating = *d.goal;
    layout(*d.client);
  }
  last_click_window_ = XCB_WINDOW_NONE;  // it wasn't a click
  if (d.zone.maximize) set_maximized(*d.client, true, true);
  else if (d.zone.tile != Tile::None) set_tile(*d.client, d.zone.tile);
}

void Wm::show_outline(const std::optional<Rect> &area) {
  if (!area) {
    if (outline_ != XCB_WINDOW_NONE) xcb_destroy_window(x_, outline_);
    outline_ = XCB_WINDOW_NONE;
    return;
  }
  if (!has_shape_) return;  // it would cover everything below
  if (outline_ == XCB_WINDOW_NONE) {
    outline_ = create_overlay(*area, style_.colors.accent);
  } else {
    const std::uint32_t values[] = {
        static_cast<std::uint32_t>(area->x), static_cast<std::uint32_t>(area->y),
        static_cast<std::uint32_t>(area->w), static_cast<std::uint32_t>(area->h)};
    xcb_configure_window(x_, outline_,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT,
                         values);
  }
  const auto t = static_cast<std::uint16_t>(style_.px(kOutlineWidth));
  const auto w = static_cast<std::uint16_t>(area->w), h = static_cast<std::uint16_t>(area->h);
  const xcb_rectangle_t rim[] = {{0, 0, w, t},
                                 {0, static_cast<std::int16_t>(h - t), w, t},
                                 {0, 0, t, h},
                                 {static_cast<std::int16_t>(w - t), 0, t, h}};
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                       outline_, 0, 0, 4, rim);
  xcb_map_window(x_, outline_);
}

}  // namespace nexowm
