// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where windows are: monitors, work areas, frames, stacking, visibility.
#include <xcb/randr.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

#include <algorithm>
#include <string>
#include <utility>
#include <limits>

#include "wm.hpp"

namespace nexowm {

namespace {

// Parents of dialogs can form a loop; no real chain is this long.
constexpr int kMaxTransientDepth = 16;

xcb_rectangle_t to_xcb(const Rect &r) {
  return {static_cast<std::int16_t>(r.x), static_cast<std::int16_t>(r.y),
          static_cast<std::uint16_t>(r.w), static_cast<std::uint16_t>(r.h)};
}

void configure(xcb_connection_t *conn, xcb_window_t w, const Rect &r) {
  const std::uint32_t values[] = {static_cast<std::uint32_t>(r.x), static_cast<std::uint32_t>(r.y),
                                  static_cast<std::uint32_t>(r.w), static_cast<std::uint32_t>(r.h)};
  xcb_configure_window(conn, w,
                       XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                           XCB_CONFIG_WINDOW_HEIGHT,
                       values);
}

}  // namespace

void Wm::refresh_monitors() {
  const Reply<xcb_get_geometry_reply_t> root(
      xcb_get_geometry_reply(x_, xcb_get_geometry(x_, x_.root()), nullptr));
  if (root) screen_size_ = {root->width, root->height};

  monitors_.clear();
  if (has_randr_) {
    constexpr std::uint32_t kMajor = 1, kMinor = 5;  // GetMonitors came with 1.5
    const Reply<xcb_randr_query_version_reply_t> version(xcb_randr_query_version_reply(
        x_, xcb_randr_query_version(x_, kMajor, kMinor), nullptr));
    if (version && (version->major_version > kMajor ||
                    (version->major_version == kMajor && version->minor_version >= kMinor))) {
      const Reply<xcb_randr_get_monitors_reply_t> reply(xcb_randr_get_monitors_reply(
          x_, xcb_randr_get_monitors(x_, x_.root(), 1), nullptr));
      if (reply)
        for (auto it = xcb_randr_get_monitors_monitors_iterator(reply.get()); it.rem;
             xcb_randr_monitor_info_next(&it)) {
          const Rect r{it.data->x, it.data->y, it.data->width, it.data->height};
          if (r.w == 0 || r.h == 0) continue;
          if (std::ranges::find(monitors_, r) != monitors_.end()) continue;  // mirrored
          if (it.data->primary) monitors_.insert(monitors_.begin(), r);
          else monitors_.push_back(r);
        }
    }
  }
  if (monitors_.empty()) monitors_.push_back(screen_rect());
  refresh_workareas();
}

void Wm::refresh_workareas() {
  std::vector<Strut> struts;
  for (const auto &c : clients_)
    if (c->strut) struts.push_back(*c->strut);
  workareas_.clear();
  for (const Rect &m : monitors_) workareas_.push_back(workarea(m, screen_size_, struts));

  const Atoms &a = x_.atoms();
  const Rect all = workarea(screen_rect(), screen_size_, struts);
  std::vector<std::uint32_t> areas;
  for (std::uint32_t i = 0; i < workspace_count_; ++i)
    for (const int v : {all.x, all.y, all.w, all.h}) areas.push_back(static_cast<std::uint32_t>(v));
  x_.set_cardinals(x_.root(), a._NET_WORKAREA, XCB_ATOM_CARDINAL, areas);
  x_.set_cardinals(x_.root(), a._NET_DESKTOP_GEOMETRY, XCB_ATOM_CARDINAL,
                   {static_cast<std::uint32_t>(screen_size_.w),
                    static_cast<std::uint32_t>(screen_size_.h)});
  x_.set_cardinals(x_.root(), a._NET_DESKTOP_VIEWPORT, XCB_ATOM_CARDINAL, {0, 0});
  move_notice();
}

std::size_t Wm::monitor_of(const Client &c) const { return monitor_for(c.floating, monitors_); }

Rect Wm::target_client_rect(const Client &c) const {
  const std::size_t monitor = monitor_of(c);
  if (c.fullscreen) return monitors_[monitor];
  if (c.is_floating()) return c.floating;

  const Extents e = extents_for(c);
  const Rect &wa = workareas_[monitor];
  Rect frame = grow(c.floating, e);
  if (c.tile != Tile::None) {
    frame = tile_rect(c.tile, wa);
  } else {
    if (c.max_horz) {
      frame.x = wa.x;
      frame.w = wa.w;
    }
    if (c.max_vert) {
      frame.y = wa.y;
      frame.h = wa.h;
    }
  }
  // Windows that draw their own shadow are larger than they look.
  return grow(shrink(frame, e), c.csd);
}

void Wm::layout(Client &c) {
  const Rect client = clamp_to_protocol(target_client_rect(c));
  const Extents e = extents_for(c);
  const Rect frame = grow(client, e);
  const bool resized = !c.laid_out || c.client_rect.w != client.w ||
                       c.client_rect.h != client.h || c.extents != e;
  const bool moved = !c.laid_out || c.frame_rect != frame;
  const bool extents_changed = !c.laid_out || c.extents != e;
  c.client_rect = client;
  c.frame_rect = frame;
  c.extents = e;
  c.laid_out = true;

  if (moved) {
    configure(x_, c.frame, frame);
    const int g = style_.grab_width;
    configure(x_, c.handle, grow(frame, {g, g, g, g}));
  }
  if (resized) {
    configure(x_, c.window, {e.left, e.top, client.w, client.h});
    update_shape(c);
    c.needs_redraw = true;
  }
  if (extents_changed) write_extents(c);
  write_look(c);

  // The real event has coordinates relative to the frame; ICCCM 4.2.3 wants
  // the ones on the screen to be told.
  xcb_configure_notify_event_t event{};
  event.response_type = XCB_CONFIGURE_NOTIFY;
  event.event = c.window;
  event.window = c.window;
  event.above_sibling = XCB_WINDOW_NONE;
  event.x = static_cast<std::int16_t>(client.x);
  event.y = static_cast<std::int16_t>(client.y);
  event.width = static_cast<std::uint16_t>(client.w);
  event.height = static_cast<std::uint16_t>(client.h);
  xcb_send_event(x_, 0, c.window, XCB_EVENT_MASK_STRUCTURE_NOTIFY,
                 reinterpret_cast<const char *>(&event));

  if (c.mapped) {
    if (c.decorated() && c.is_floating() && c.resizable()) xcb_map_window(x_, c.handle);
    else xcb_unmap_window(x_, c.handle);
  }
}

void Wm::layout_all() {
  for (const auto &c : clients_) {
    if (!c->is_furniture()) {
      // A window left behind by a monitor that is gone comes back.
      const Rect frame = grow(c->floating, extents_for(*c));
      const Rect title{frame.x, frame.y, frame.w, std::max(1, extents_for(*c).top)};
      const bool reachable = std::ranges::any_of(
          monitors_, [&](const Rect &m) { return overlap_area(title, m) > 0; });
      if (!reachable)
        c->floating = shrink(fit_inside(frame, workareas_[monitor_of(*c)]), extents_for(*c));
    }
    layout(*c);
  }
}

void Wm::round_overlay(xcb_window_t w, Size size) {
  constexpr std::uint32_t kInUse = 3;
  x_.set_cardinals(w, x_.atoms()._NEXO_LOOK, XCB_ATOM_CARDINAL,
                   {static_cast<std::uint32_t>(style_.radius), kInUse});
  if (!has_shape_ || composited_) return;
  std::vector<xcb_rectangle_t> rects;
  for (const Rect &r : rounded(size.w, size.h, style_.radius, Corners::All))
    rects.push_back(to_xcb(r));
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                       w, 0, 0, static_cast<std::uint32_t>(rects.size()), rects.data());
}

// What a compositor should make of the frame: the radius of its corners, and
// how high it stands (see compositor/soft.hpp).
void Wm::write_look(Client &c) {
  constexpr std::uint32_t kWindow = 2, kWindowInUse = 3;
  std::vector<std::uint32_t> look;
  if (c.is_furniture() || c.type == WindowType::Notification) look = c.own_look;
  else if (!c.decorated() && c.is_floating() && !c.own_look.empty())  // one without a frame that wants round corners
    look = {c.own_look[0], &c == active_ ? kWindowInUse : kWindow};
  else if (c.decorated() && c.is_floating())
    look = {static_cast<std::uint32_t>(style_.radius), &c == active_ ? kWindowInUse : kWindow,
            edge_colour(style_, look_of(c)), static_cast<std::uint32_t>(style_.border)};
  if (look == c.look) return;
  c.look = look;
  update_corner_lines(c, c.corner_lines[0] != XCB_WINDOW_NONE);  // in the new colour
  if (look.empty()) xcb_delete_property(x_, c.frame, x_.atoms()._NEXO_LOOK);
  else x_.set_cardinals(c.frame, x_.atoms()._NEXO_LOOK, XCB_ATOM_CARDINAL, look);
}

void Wm::watch_compositor() {
  if (!x_.has_extension(&xcb_xfixes_id)) return;
  const Reply<xcb_xfixes_query_version_reply_t> version(
      xcb_xfixes_query_version_reply(x_, xcb_xfixes_query_version(x_, 2, 0), nullptr));
  if (!version) return;
  fixes_event_ = xcb_get_extension_data(x_, &xcb_xfixes_id)->first_event;
  compositor_selection_ = x_.intern("_NET_WM_CM_S" + std::to_string(x_.screen_number()));
  xcb_xfixes_select_selection_input(x_, support_, compositor_selection_,
                                    XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
                                        XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE);
  compositor_changed();
}

void Wm::compositor_changed() {
  const Reply<xcb_get_selection_owner_reply_t> owner(xcb_get_selection_owner_reply(
      x_, xcb_get_selection_owner(x_, compositor_selection_), nullptr));
  const bool there = owner && owner->owner != XCB_WINDOW_NONE;
  if (std::exchange(composited_, there) == there) return;
  for (const auto &c : clients_) update_shape(*c);
}

// Where the frame takes clicks. Programs that draw their own shadow, such as Firefox, let clicks
// through there, and so has the frame around them, or it would keep them from the windows below.
void Wm::update_input_shape(Client &c) {
  if (c.decorated()) {
    if (c.frame_lets_through) xcb_shape_mask(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, c.frame, 0, 0, XCB_PIXMAP_NONE);
    c.frame_lets_through = false;
    return;
  }
  xcb_shape_combine(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_SHAPE_SK_INPUT, c.frame, 0, 0, c.window);
  c.frame_lets_through = true;
  if (c.csd == Extents{}) return;
  // Also when the program hasn't said so itself. Its edges for resizing are in the shadow.
  constexpr int kEdge = 10;  // pixels, as in GTK
  const auto outside = [](int shadow) { return std::max(shadow - kEdge, 0); };
  const Extents e{outside(c.csd.left), outside(c.csd.right), outside(c.csd.top), outside(c.csd.bottom)};
  const xcb_rectangle_t used = to_xcb(shrink({0, 0, c.frame_rect.w, c.frame_rect.h}, e));
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_INTERSECT, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, c.frame, 0, 0, 1, &used);
}

void Wm::update_shape(Client &c) {
  if (!has_shape_) return;
  update_input_shape(c);
  // A compositor has smoother corners than whole pixels can make.
  const bool rounded_corners = c.decorated() && c.is_floating() && !composited_;
  update_corner_lines(c, rounded_corners && !c.shaped);
  if (!rounded_corners && !c.shaped) {
    if (c.frame_shaped)
      xcb_shape_mask(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, c.frame, 0, 0, XCB_PIXMAP_NONE);
    c.frame_shaped = false;
    return;
  }
  // Without the client's own shape the frame is one area; with it, only the
  // title bar is, and the client's shape is added below.
  const int height = c.shaped ? c.extents.top : c.frame_rect.h;
  std::vector<xcb_rectangle_t> rects;
  if (height > 0)
    for (const Rect &r : rounded(c.frame_rect.w, height, rounded_corners ? style_.radius : 0,
                                 c.shaped ? Corners::Top : Corners::All))
      rects.push_back(to_xcb(r));
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                       c.frame, 0, 0, static_cast<std::uint32_t>(rects.size()), rects.data());
  if (c.shaped)
    xcb_shape_combine(x_, XCB_SHAPE_SO_UNION, XCB_SHAPE_SK_BOUNDING, XCB_SHAPE_SK_BOUNDING,
                      c.frame, static_cast<std::int16_t>(c.extents.left),
                      static_cast<std::int16_t>(c.extents.top), c.window);
  c.frame_shaped = true;
}

// The program's window covers the frame in the round corners, and its line with
// it. Small windows in the shape of that line, which let the mouse through, are
// put over it.
void Wm::update_corner_lines(Client &c, bool wanted) {
  const int r = style_.radius;
  wanted = wanted && has_shape_ && r > 0 && c.frame_rect.w >= 2 * r && c.frame_rect.h >= 2 * r;
  if (!wanted) {
    for (xcb_window_t &w : c.corner_lines)
      if (w != XCB_WINDOW_NONE) xcb_destroy_window(x_, std::exchange(w, XCB_WINDOW_NONE));
    return;
  }
  constexpr std::uint32_t kSolid = 0xFF000000;  // for frames that can be seen through
  const std::uint32_t colour = edge_colour(style_, look_of(c)) | kSolid;
  for (const bool right : {false, true}) {
    xcb_window_t &w = c.corner_lines.at(right ? 1 : 0);
    if (w == XCB_WINDOW_NONE) {
      w = xcb_generate_id(x_);
      const std::uint32_t values[] = {colour, 1};
      xcb_create_window(x_, XCB_COPY_FROM_PARENT, w, c.frame, 0, 0, static_cast<std::uint16_t>(r),
                        static_cast<std::uint16_t>(r), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                        XCB_COPY_FROM_PARENT, XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT, values);
      std::vector<xcb_rectangle_t> rects;
      for (const Rect &part : corner_line(r, style_.border, right)) rects.push_back(to_xcb(part));
      xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED, w, 0, 0,
                           static_cast<std::uint32_t>(rects.size()), rects.data());
      xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, w, 0, 0, 0, nullptr);
    } else {
      xcb_change_window_attributes(x_, w, XCB_CW_BACK_PIXEL, &colour);
      xcb_clear_area(x_, 0, w, 0, 0, 0, 0);
    }
    const std::uint32_t place[] = {static_cast<std::uint32_t>(right ? c.frame_rect.w - r : 0),
                                   static_cast<std::uint32_t>(c.frame_rect.h - r), XCB_STACK_MODE_ABOVE};
    xcb_configure_window(x_, w, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_STACK_MODE, place);
    xcb_map_window(x_, w);
  }
}

Client *Wm::top_parent(Client *c) const {
  for (int i = 0; c && i < kMaxTransientDepth; ++i) {
    Client *parent = find(c->transient_for);
    if (!parent) break;
    c = parent;
  }
  return c;
}

int Wm::layer(const Client &c) const {
  enum { kDesktopLayer, kBelowLayer, kNormalLayer, kAboveLayer, kFullscreenLayer, kPanelLayer, kNotifyLayer };
  const auto own = [&](const Client &w) -> int {
    if (w.type == WindowType::Desktop) return kDesktopLayer;
    if (w.type == WindowType::Notification) return kNotifyLayer;
    if (w.type == WindowType::Dock && w.in_front) return kPanelLayer;
    // Only while it is used: other windows can be put over a fullscreen one.
    if (w.fullscreen && active_ && top_parent(active_) == top_parent(const_cast<Client *>(&w)))
      return kFullscreenLayer;
    if (w.below) return kBelowLayer;
    if (w.type == WindowType::Dock || w.above) return kAboveLayer;
    return kNormalLayer;
  };
  int result = own(c);
  // A dialog is never below the window it belongs to.
  const Client *w = &c;
  for (int i = 0; i < kMaxTransientDepth; ++i) {
    w = find(w->transient_for);
    if (!w) break;
    result = std::max(result, own(*w));
  }
  return result;
}

void Wm::raise(Client &c) {
  // The window's whole family comes up: parents first, then their dialogs,
  // and the window itself last among its siblings.
  std::vector<Client *> chain;
  Client *w = &c;
  for (int i = 0; w && i < kMaxTransientDepth; ++i) {
    if (std::ranges::find(chain, w) != chain.end()) break;
    chain.push_back(w);
    w = find(w->transient_for);
  }
  std::vector<Client *> family(chain.rbegin(), chain.rend());
  for (std::size_t i = 0; i < family.size(); ++i) {
    // Dialogs of the raised window go above it.
    for (Client *other : stack_)
      if (find(other->transient_for) == family[i] &&
          std::ranges::find(family, other) == family.end()) {
        if (i + 1 >= chain.size()) family.push_back(other);
        else family.insert(family.begin() + static_cast<std::ptrdiff_t>(i) + 1, other), ++i;
      }
  }
  for (Client *member : family) {
    std::erase(stack_, member);
    stack_.push_back(member);
  }
  stack_dirty_ = true;
}

void Wm::lower(Client &c) {
  std::erase(stack_, &c);
  stack_.insert(stack_.begin(), &c);
  stack_dirty_ = true;
}

void Wm::restack() {
  std::vector<Client *> order = stack_;
  std::ranges::stable_sort(order, {}, [this](const Client *c) { return layer(*c); });

  std::vector<xcb_window_t> windows;  // top to bottom
  if (menu_) windows.push_back(menu_->window);
  if (notice_) windows.push_back(notice_->window);  // over everything until it is read
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    windows.push_back((*it)->frame);
    windows.push_back((*it)->handle);
  }
  if (windows != stacked_) {
    // Each below the one before. The topmost stays where it is, so menus and
    // tooltips, which we don't manage, stay above.
    for (std::size_t i = 1; i < windows.size(); ++i) {
      const std::uint32_t values[] = {windows[i - 1], XCB_STACK_MODE_BELOW};
      xcb_configure_window(x_, windows[i],
                           XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, values);
    }
    stacked_ = std::move(windows);
  }

  std::vector<std::uint32_t> list;
  for (const Client *c : order) list.push_back(c->window);
  x_.set_cardinals(x_.root(), x_.atoms()._NET_CLIENT_LIST_STACKING, XCB_ATOM_WINDOW, list);
}

bool Wm::should_show(const Client &c) const {
  if (c.minimized) return false;
  if (const Client *parent = find(c.transient_for); parent && parent->minimized) return false;
  if (showing_desktop_ && !c.is_furniture()) return false;
  return c.workspace == kAllWorkspaces || c.workspace == workspace_;
}

void Wm::update_visibility(Client &c) {
  const bool show = should_show(c);
  if (show == c.mapped) return;
  if (show) {
    show_window(c);
    write_wm_state(c, kNormalState);
  } else {
    if (drag_ && drag_->client == &c) end_drag();  // hiding it ends the server's grab
    hide_window(c);
    write_wm_state(c, kIconicState);
  }
}

void Wm::update_all_visibility() {
  // Show first, then hide, from the top down: less of the desktop flashes by.
  for (auto it = stack_.rbegin(); it != stack_.rend(); ++it)
    if (should_show(**it)) update_visibility(**it);
  for (Client *c : stack_) update_visibility(*c);
}

void Wm::show_window(Client &c) {
  c.mapped = true;
  c.needs_redraw = true;
  xcb_map_window(x_, c.window);
  if (c.decorated() && c.is_floating() && c.resizable()) xcb_map_window(x_, c.handle);
  xcb_map_window(x_, c.frame);
}

void Wm::hide_window(Client &c) {
  c.mapped = false;
  // Not listening while we unmap tells our unmapping from the program's own.
  const std::uint32_t quiet = kFrameEvents & ~std::uint32_t{XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY};
  xcb_change_window_attributes(x_, c.frame, XCB_CW_EVENT_MASK, &quiet);
  xcb_unmap_window(x_, c.frame);
  xcb_unmap_window(x_, c.handle);
  xcb_unmap_window(x_, c.window);
  xcb_change_window_attributes(x_, c.frame, XCB_CW_EVENT_MASK, &kFrameEvents);
}

}  // namespace nexowm
