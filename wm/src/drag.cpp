// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Moving and resizing windows with the pointer.
#include <xcb/shape.h>

#include <algorithm>
#include <cstdlib>

#include "wm.hpp"

namespace nexowm {

namespace {

constexpr double kDragThreshold = 4;  // movement below this is still a click
constexpr double kDropEdge = 3;       // how close to a screen edge tiles a window
constexpr double kOutlineWidth = 3;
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

void Wm::load_cursors() {
  for (const auto &[edges, cursor] : cursors_) xcb_free_cursor(x_, cursor);  // windows keep theirs
  cursors_.clear();
  if (cursor_context_) xcb_cursor_context_free(cursor_context_);
  if (xcb_cursor_context_new(x_, x_.screen(), &cursor_context_) < 0) cursor_context_ = nullptr;
  set_cursor(x_.root(), kNoEdge);
  for (const auto &c : clients_) {
    if (c->cursor_edges == kNoEdge) continue;  // it has the root window's
    set_cursor(c->frame, c->cursor_edges);
    set_cursor(c->handle, c->cursor_edges);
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

bool Wm::grab_pointer() {
  const Reply<xcb_grab_pointer_reply_t> grab(xcb_grab_pointer_reply(
      x_,
      xcb_grab_pointer(x_, 0, x_.root(), kDragEvents, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC,
                       XCB_WINDOW_NONE, XCB_CURSOR_NONE, XCB_CURRENT_TIME),
      nullptr));
  if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS) return false;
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
  if (drag_ || switch_ || c.is_furniture() || c.fullscreen) return;
  if (resize && !c.resizable()) return;

  if (!pointer_held && !grab_pointer()) return;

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
  c.draws_late = false;
  drag_ = drag;
}

void Wm::update_drag() {
  Drag &d = *drag_;
  d.dirty = false;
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
  c.floating = shrink(frame, c.extents);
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
  if (!d.client || !d.moved) return;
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
