// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "compositor.hpp"

#include <poll.h>
#include <xcb/composite.h>
#include <xcb/present.h>
#include <xcb/randr.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "soft.hpp"

namespace nexowm {

namespace {

constexpr std::uint8_t kAlphaDepth = 8, kArgbDepth = 32;
constexpr std::uint32_t kOpaque = 0xffffffffU;
constexpr int kMostRadius = 64;
constexpr std::size_t kMostRects = 24;  // to draw again; more become one around them
constexpr std::size_t kMostShape = 2000;
constexpr std::chrono::milliseconds kPatience{250};  // for the server to show a picture

template <typename T>
const T &as(const xcb_generic_event_t &event) {
  return reinterpret_cast<const T &>(event);  // the type byte says which one it is
}

Rect intersect(const Rect &a, const Rect &b) {
  const int x = std::max(a.x, b.x), y = std::max(a.y, b.y);
  return {x, y, std::min(a.right(), b.right()) - x, std::min(a.bottom(), b.bottom()) - y};
}

bool empty(const Rect &r) { return r.w <= 0 || r.h <= 0; }

Rect around(const std::vector<Rect> &rects) {
  if (rects.empty()) return {};
  int x = rects[0].x, y = rects[0].y, right = rects[0].right(), bottom = rects[0].bottom();
  for (const Rect &r : rects) {
    x = std::min(x, r.x);
    y = std::min(y, r.y);
    right = std::max(right, r.right());
    bottom = std::max(bottom, r.bottom());
  }
  return {x, y, right - x, bottom - y};
}

bool contains(const Rect &outer, const Rect &inner) {
  return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
         inner.bottom() <= outer.bottom();
}

xcb_rectangle_t to_xcb(const Rect &r) {  // of the screen, so it fits
  return {static_cast<std::int16_t>(r.x), static_cast<std::int16_t>(r.y),
          static_cast<std::uint16_t>(r.w), static_cast<std::uint16_t>(r.h)};
}

std::vector<xcb_rectangle_t> to_xcb(const std::vector<Rect> &rects) {
  std::vector<xcb_rectangle_t> out;
  for (const Rect &r : rects) out.push_back(to_xcb(r));
  return out;
}

std::int16_t s16(int v) { return static_cast<std::int16_t>(v); }
std::uint16_t u16(int v) { return static_cast<std::uint16_t>(v); }

}  // namespace

Compositor::Compositor(X11 &x) : x_(x) {
  check_extensions();
  find_formats();
  acquire_selection();
  take_screen();
}

void Compositor::check_extensions() {
  for (const auto &[extension, name] :
       {std::pair{&xcb_composite_id, "Composite"}, {&xcb_damage_id, "DAMAGE"}, {&xcb_xfixes_id, "XFIXES"},
        {&xcb_render_id, "RENDER"}, {&xcb_shape_id, "SHAPE"}, {&xcb_present_id, "Present"}})
    if (!x_.has_extension(extension))
      throw std::runtime_error(std::string("the X server has no ") + name);
  // Each has to be told which version we speak before anything else.
  const Reply<xcb_composite_query_version_reply_t> composite(xcb_composite_query_version_reply(
      x_, xcb_composite_query_version(x_, 0, 4), nullptr));
  const Reply<xcb_damage_query_version_reply_t> damage(
      xcb_damage_query_version_reply(x_, xcb_damage_query_version(x_, 1, 1), nullptr));
  const Reply<xcb_xfixes_query_version_reply_t> fixes(
      xcb_xfixes_query_version_reply(x_, xcb_xfixes_query_version(x_, 5, 0), nullptr));
  const Reply<xcb_render_query_version_reply_t> render(
      xcb_render_query_version_reply(x_, xcb_render_query_version(x_, 0, 11), nullptr));
  const Reply<xcb_present_query_version_reply_t> present_version(
      xcb_present_query_version_reply(x_, xcb_present_query_version(x_, 1, 0), nullptr));
  if (!composite || (composite->major_version == 0 && composite->minor_version < 3) || !damage ||
      !fixes || fixes->major_version < 2 || !render || !present_version)
    throw std::runtime_error("the X server's extensions are too old");
  damage_event_ = xcb_get_extension_data(x_, &xcb_damage_id)->first_event;
  shape_event_ = xcb_get_extension_data(x_, &xcb_shape_id)->first_event;
  present_opcode_ = xcb_get_extension_data(x_, &xcb_present_id)->major_opcode;
  if (x_.has_extension(&xcb_randr_id))
    randr_event_ = xcb_get_extension_data(x_, &xcb_randr_id)->first_event;
}

void Compositor::find_formats() {
  const Reply<xcb_render_query_pict_formats_reply_t> reply(
      xcb_render_query_pict_formats_reply(x_, xcb_render_query_pict_formats(x_), nullptr));
  if (!reply) throw std::runtime_error("cannot read the formats of pictures");
  std::map<xcb_render_pictformat_t, xcb_render_directformat_t> direct;
  for (auto it = xcb_render_query_pict_formats_formats_iterator(reply.get()); it.rem;
       xcb_render_pictforminfo_next(&it)) {
    direct[it.data->id] = it.data->direct;
    if (it.data->type == XCB_RENDER_PICT_TYPE_DIRECT && it.data->depth == kAlphaDepth &&
        it.data->direct.alpha_mask == 0xff)
      alpha_format_ = it.data->id;
  }
  for (auto screen = xcb_render_query_pict_formats_screens_iterator(reply.get()); screen.rem;
       xcb_render_pictscreen_next(&screen))
    for (auto depth = xcb_render_pictscreen_depths_iterator(screen.data); depth.rem;
         xcb_render_pictdepth_next(&depth))
      for (auto visual = xcb_render_pictdepth_visuals_iterator(depth.data); visual.rem;
           xcb_render_pictvisual_next(&visual)) {
        formats_[visual.data->visual] = visual.data->format;
        direct_formats_[visual.data->visual] = direct[visual.data->format];
      }
  if (!alpha_format_ || !formats_.contains(x_.screen()->root_visual))
    throw std::runtime_error("the X server lacks a format for pictures");
}

void Compositor::acquire_selection() {
  const xcb_atom_t selection = x_.intern("_NET_WM_CM_S" + std::to_string(x_.screen_number()));
  const auto owner = [&] {
    const Reply<xcb_get_selection_owner_reply_t> reply(
        xcb_get_selection_owner_reply(x_, xcb_get_selection_owner(x_, selection), nullptr));
    return reply ? reply->owner : xcb_window_t{XCB_WINDOW_NONE};
  };
  if (owner() != XCB_WINDOW_NONE) throw std::runtime_error("another compositor is running");
  owner_ = xcb_generate_id(x_);
  const std::uint32_t override_redirect = 1;
  xcb_create_window(x_, 0, owner_, x_.root(), -100, -100, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT, &override_redirect);
  x_.set_utf8(owner_, x_.atoms()._NET_WM_NAME, "nexo-compositor");
  // Without a time: nobody else had it, and we only start once.
  xcb_set_selection_owner(x_, owner_, selection, XCB_CURRENT_TIME);
  if (owner() != owner_) throw std::runtime_error("another compositor was faster");
}

void Compositor::take_screen() {
  // Nothing may change between the list of the windows and our events.
  xcb_grab_server(x_);
  const std::uint32_t events = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
  xcb_change_window_attributes(x_, x_.root(), XCB_CW_EVENT_MASK, &events);
  Reply<xcb_generic_error_t> refused(xcb_request_check(
      x_, xcb_composite_redirect_subwindows_checked(x_, x_.root(), XCB_COMPOSITE_REDIRECT_MANUAL)));
  if (refused) throw std::runtime_error("another program puts the windows together already");
  const Reply<xcb_composite_get_overlay_window_reply_t> overlay(xcb_composite_get_overlay_window_reply(
      x_, xcb_composite_get_overlay_window(x_, x_.root()), nullptr));
  if (!overlay) throw std::runtime_error("cannot get the overlay window");
  overlay_ = overlay->overlay_win;
  // The pointer goes through it to the windows.
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, overlay_, 0,
                       0, 0, nullptr);
  xcb_present_select_input(x_, xcb_generate_id(x_), overlay_,
                           XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);
  if (randr_event_)
    xcb_randr_select_input(x_, x_.root(), XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE |
                                              XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE);
  const Reply<xcb_get_geometry_reply_t> root(
      xcb_get_geometry_reply(x_, xcb_get_geometry(x_, x_.root()), nullptr));
  if (root) screen_ = {root->width, root->height};
  black_ = xcb_generate_id(x_);
  xcb_render_create_solid_fill(x_, black_, {0, 0, 0, 0xffff});
  make_buffer();
  read_monitors();
  if (const Reply<xcb_query_tree_reply_t> tree(
          xcb_query_tree_reply(x_, xcb_query_tree(x_, x_.root()), nullptr));
      tree) {
    const xcb_window_t *children = xcb_query_tree_children(tree.get());
    for (int i = 0; i < xcb_query_tree_children_length(tree.get()); ++i) add(children[i]);
  }
  xcb_ungrab_server(x_);
}

void Compositor::make_buffer() {
  if (canvas_) xcb_render_free_picture(x_, canvas_);
  if (buffer_) xcb_free_pixmap(x_, buffer_);
  buffer_ = xcb_generate_id(x_);
  xcb_create_pixmap(x_, x_.screen()->root_depth, buffer_, x_.root(), u16(screen_.w), u16(screen_.h));
  canvas_ = xcb_generate_id(x_);
  xcb_render_create_picture(x_, canvas_, buffer_, formats_.at(x_.screen()->root_visual), 0, nullptr);
  idle_ = shown_ = true;  // what was on its way was for the old one
  ++serial_;
  spoil({0, 0, screen_.w, screen_.h});
}

void Compositor::read_monitors() {
  monitors_.clear();
  if (randr_event_) {
    const Reply<xcb_randr_get_monitors_reply_t> reply(
        xcb_randr_get_monitors_reply(x_, xcb_randr_get_monitors(x_, x_.root(), 1), nullptr));
    if (reply)
      for (auto it = xcb_randr_get_monitors_monitors_iterator(reply.get()); it.rem;
           xcb_randr_monitor_info_next(&it))
        monitors_.push_back({it.data->x, it.data->y, it.data->width, it.data->height});
  }
  if (monitors_.empty()) monitors_.push_back({0, 0, screen_.w, screen_.h});
  check_direct_ = true;
}

// --- the windows ------------------------------------------------------------------

Compositor::Windows::iterator Compositor::find(xcb_window_t id) {
  return std::ranges::find(windows_, id, &Window::id);
}

void Compositor::add(xcb_window_t id) {
  if (id == overlay_ || find(id) != windows_.end()) return;
  const Reply<xcb_get_window_attributes_reply_t> attributes(
      xcb_get_window_attributes_reply(x_, xcb_get_window_attributes(x_, id), nullptr));
  const Reply<xcb_get_geometry_reply_t> geometry(
      xcb_get_geometry_reply(x_, xcb_get_geometry(x_, id), nullptr));
  if (!attributes || !geometry || attributes->_class != XCB_WINDOW_CLASS_INPUT_OUTPUT) return;
  const auto format = direct_formats_.find(attributes->visual);
  if (format == direct_formats_.end()) return;
  Window w;
  w.id = id;
  const int border = 2 * geometry->border_width;
  w.rect = {geometry->x, geometry->y, geometry->width + border, geometry->height + border};
  w.visual = attributes->visual;
  w.depth = geometry->depth;
  w.alpha = geometry->depth == kArgbDepth && format->second.alpha_mask != 0;
  const std::uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_change_window_attributes(x_, id, XCB_CW_EVENT_MASK, &events);
  xcb_shape_select_input(x_, id, 1);
  w.damage = xcb_generate_id(x_);
  xcb_damage_create(x_, w.damage, id, XCB_DAMAGE_REPORT_LEVEL_BOUNDING_BOX);
  read_look(w);
  read_opacity(w);
  read_shape(w);
  windows_.push_back(std::move(w));
  if (attributes->map_state != XCB_MAP_STATE_UNMAPPED) map(windows_.back());
}

void Compositor::remove(Windows::iterator w) {
  unmap(*w);
  // Its damage object went with it if it was destroyed; then this is an error
  // that nobody minds.
  xcb_damage_destroy(x_, w->damage);
  windows_.erase(w);
}

void Compositor::put_above(Windows::iterator w, xcb_window_t sibling) {
  // The sibling below it; none: it is the lowest.
  auto to = windows_.begin();
  if (sibling != XCB_WINDOW_NONE) {
    to = find(sibling);
    // One we don't show, an input-only window: where we are stays right
    // enough only if we look at the real order.
    if (to == windows_.end()) {
      const Reply<xcb_query_tree_reply_t> tree(
          xcb_query_tree_reply(x_, xcb_query_tree(x_, x_.root()), nullptr));
      if (!tree) return;
      const xcb_window_t *children = xcb_query_tree_children(tree.get());
      const int count = xcb_query_tree_children_length(tree.get());
      to = windows_.begin();
      for (int i = 0; i < count && children[i] != w->id; ++i)
        if (const auto below = find(children[i]); below != windows_.end()) to = std::next(below);
    } else {
      ++to;
    }
  }
  if (to == w || to == std::next(w)) return;
  windows_.splice(to, windows_, w);
  if (w->mapped) spoil(extents(*w));
  check_direct_ = true;
}

void Compositor::read_look(Window &w) {
  const std::vector<std::uint32_t> look =
      x_.cardinals(w.id, x_.atoms()._NEXO_LOOK, XCB_ATOM_CARDINAL, 4);
  constexpr std::uint32_t kMost = kMostRadius;
  w.radius = look.empty() ? 0 : static_cast<int>(std::min(look[0], kMost));
  w.shadow = look.size() < 2 ? 0 : static_cast<int>(std::min<std::uint32_t>(look[1], kShadowKinds));
  w.line_width = look.size() < 4 ? 0 : std::min(static_cast<int>(std::min(look[3], kMost)), w.radius);
  w.line = w.line_width > 0 ? look[2] : 0;
  drop_mask(w);
}

void Compositor::read_opacity(Window &w) {
  const std::vector<std::uint32_t> opacity =
      x_.cardinals(w.id, x_.atoms()._NET_WM_WINDOW_OPACITY, XCB_ATOM_CARDINAL, 1);
  w.opacity = opacity.empty() ? kOpaque : opacity[0];
  drop_mask(w);
}

void Compositor::read_shape(Window &w) {
  w.shape.clear();
  const Reply<xcb_shape_query_extents_reply_t> shape(
      xcb_shape_query_extents_reply(x_, xcb_shape_query_extents(x_, w.id), nullptr));
  w.shaped = shape && shape->bounding_shaped;
  if (!w.shaped) return;
  const Reply<xcb_shape_get_rectangles_reply_t> rects(xcb_shape_get_rectangles_reply(
      x_, xcb_shape_get_rectangles(x_, w.id, XCB_SHAPE_SK_BOUNDING), nullptr));
  if (!rects) return;
  const xcb_rectangle_t *all = xcb_shape_get_rectangles_rectangles(rects.get());
  const auto count = static_cast<std::size_t>(xcb_shape_get_rectangles_rectangles_length(rects.get()));
  for (std::size_t i = 0; i < count; ++i)
    w.shape.push_back({all[i].x, all[i].y, all[i].width, all[i].height});
  if (count > kMostShape) w.shape = {around(w.shape)};  // rather its corners than a slow screen
}

void Compositor::map(Window &w) {
  if (w.mapped) return;
  w.mapped = true;
  w.damaged = true;  // so that its damage starts from nothing
  spoil(extents(w));
  check_direct_ = true;
}

void Compositor::unmap(Window &w) {
  if (!w.mapped) return;
  if (w.id == direct_) show_directly(nullptr);
  w.mapped = false;
  spoil(extents(w));
  drop_picture(w);
  drop_mask(w);
  check_direct_ = true;
}

void Compositor::drop_picture(Window &w) {
  if (w.picture) xcb_render_free_picture(x_, w.picture);
  if (w.pixmap) xcb_free_pixmap(x_, w.pixmap);
  w.picture = w.pixmap = XCB_NONE;
}

void Compositor::drop_mask(Window &w) {
  if (w.mask) xcb_render_free_picture(x_, w.mask);
  w.mask = XCB_NONE;
}

bool Compositor::ready(Window &w) {
  if (w.picture) return true;
  // Its contents stay in this pixmap until the window has another size.
  w.pixmap = xcb_generate_id(x_);
  const Reply<xcb_generic_error_t> gone(
      xcb_request_check(x_, xcb_composite_name_window_pixmap_checked(x_, w.id, w.pixmap)));
  if (gone) {  // it is just going away; its event will come
    w.pixmap = XCB_NONE;
    return false;
  }
  w.picture = xcb_generate_id(x_);
  xcb_render_create_picture(x_, w.picture, w.pixmap, formats_.at(w.visual), 0, nullptr);
  return true;
}

// --- events -------------------------------------------------------------------------

bool Compositor::run() {
  while (running_) {
    Event event(xcb_poll_for_event(x_));
    for (; event; event.reset(xcb_poll_for_event(x_))) handle(*event);
    if (xcb_connection_has_error(x_)) return false;
    if (!running_) break;
    const bool waiting = !(idle_ && shown_);
    const auto waited = std::chrono::steady_clock::now() - sent_;
    // A driver that never answers must not freeze the screen.
    if (waiting && waited > kPatience) idle_ = shown_ = true;
    if (idle_ && shown_ && !spoilt_.empty()) paint();
    xcb_flush(x_);
    if (Event more{xcb_poll_for_queued_event(x_)}; more) {  // came while we asked something
      handle(*more);
      continue;
    }
    pollfd fd{xcb_get_file_descriptor(x_), POLLIN, 0};
    const int timeout = idle_ && shown_ ? -1 : static_cast<int>(kPatience.count());
    if (poll(&fd, 1, timeout) < 0 && errno != EINTR) return false;
  }
  return true;
}

void Compositor::handle(const xcb_generic_event_t &event) {
  const std::uint8_t type = event.response_type & 0x7f;
  if (type == damage_event_ + XCB_DAMAGE_NOTIFY) {
    const auto &e = as<xcb_damage_notify_event_t>(event);
    const auto w = find(e.drawable);
    if (w == windows_.end() || !w->mapped) return;
    w->damaged = true;
    if (!w->direct)
      spoil(intersect({w->rect.x + e.area.x, w->rect.y + e.area.y, e.area.width, e.area.height}, w->rect));
    return;
  }
  if (type == shape_event_ + XCB_SHAPE_NOTIFY) {
    const auto &e = as<xcb_shape_notify_event_t>(event);
    const auto w = find(e.affected_window);
    if (w == windows_.end() || e.shape_kind != XCB_SHAPE_SK_BOUNDING) return;
    read_shape(*w);
    if (w->mapped) spoil(extents(*w));
    check_direct_ = true;
    return;
  }
  if (randr_event_ && (type == randr_event_ + XCB_RANDR_SCREEN_CHANGE_NOTIFY ||
                       type == randr_event_ + XCB_RANDR_NOTIFY))
    return read_monitors();
  switch (type) {
    case XCB_CREATE_NOTIFY: {
      const auto &e = as<xcb_create_notify_event_t>(event);
      if (e.parent == x_.root()) add(e.window);
      return;
    }
    case XCB_DESTROY_NOTIFY:
      if (const auto w = find(as<xcb_destroy_notify_event_t>(event).window); w != windows_.end()) remove(w);
      return;
    case XCB_REPARENT_NOTIFY: {
      const auto &e = as<xcb_reparent_notify_event_t>(event);
      if (e.parent == x_.root()) add(e.window);
      else if (const auto w = find(e.window); w != windows_.end()) remove(w);
      return;
    }
    case XCB_MAP_NOTIFY:
      if (const auto w = find(as<xcb_map_notify_event_t>(event).window); w != windows_.end()) map(*w);
      return;
    case XCB_UNMAP_NOTIFY:
      if (const auto w = find(as<xcb_unmap_notify_event_t>(event).window); w != windows_.end()) unmap(*w);
      return;
    case XCB_CONFIGURE_NOTIFY: return on_configure(as<xcb_configure_notify_event_t>(event));
    case XCB_CIRCULATE_NOTIFY: {
      const auto &e = as<xcb_circulate_notify_event_t>(event);
      const auto w = find(e.window);
      if (w == windows_.end()) return;
      if (e.place == XCB_PLACE_ON_TOP) windows_.splice(windows_.end(), windows_, w);
      else windows_.splice(windows_.begin(), windows_, w);
      if (w->mapped) spoil(extents(*w));
      check_direct_ = true;
      return;
    }
    case XCB_PROPERTY_NOTIFY: return on_property(as<xcb_property_notify_event_t>(event));
    case XCB_SELECTION_CLEAR: running_ = false; return;
    case XCB_GE_GENERIC: return on_present(as<xcb_ge_generic_event_t>(event));
    default: return;  // errors are about windows that went away meanwhile
  }
}

void Compositor::on_configure(const xcb_configure_notify_event_t &e) {
  if (e.window == x_.root()) {
    if (screen_.w == e.width && screen_.h == e.height) return;
    screen_ = {e.width, e.height};
    make_buffer();
    return read_monitors();
  }
  const Rect now{e.x, e.y, e.width + 2 * e.border_width, e.height + 2 * e.border_width};
  const auto w = find(e.window);
  if (w == windows_.end()) return;
  if (now != w->rect) {
    if (w->mapped) spoil(extents(*w));
    if (now.w != w->rect.w || now.h != w->rect.h) {
      drop_picture(*w);
      drop_mask(*w);
    }
    w->rect = now;
    if (w->mapped) spoil(extents(*w));
    check_direct_ = true;
  }
  put_above(w, e.above_sibling);
}

void Compositor::on_property(const xcb_property_notify_event_t &e) {
  const auto w = find(e.window);
  if (w == windows_.end()) return;
  const bool look = e.atom == x_.atoms()._NEXO_LOOK;
  if (!look && e.atom != x_.atoms()._NET_WM_WINDOW_OPACITY) return;
  if (w->mapped) spoil(extents(*w));
  if (look) read_look(*w);
  else read_opacity(*w);
  if (w->mapped) spoil(extents(*w));
  check_direct_ = true;
}

void Compositor::on_present(const xcb_ge_generic_event_t &e) {
  if (e.extension != present_opcode_) return;
  if (e.event_type == XCB_PRESENT_COMPLETE_NOTIFY) {
    if (reinterpret_cast<const xcb_present_complete_notify_event_t &>(e).serial == serial_) shown_ = true;
  } else if (e.event_type == XCB_PRESENT_IDLE_NOTIFY) {
    if (reinterpret_cast<const xcb_present_idle_notify_event_t &>(e).serial == serial_) idle_ = true;
  }
}

// --- drawing ------------------------------------------------------------------------

Rect Compositor::extents(const Window &w) {
  if (w.shadow == 0) return w.rect;
  const ShadowKind &kind = shadow_kind(w.shadow);
  const int reach = shadow_reach(kind);
  return {w.rect.x - reach, w.rect.y - reach, w.rect.w + 2 * reach, w.rect.h + 2 * reach + kind.drop};
}

void Compositor::spoil(const Rect &r) {
  const Rect seen = intersect(r, {0, 0, screen_.w, screen_.h});
  if (empty(seen)) return;
  for (const Rect &old : spoilt_)
    if (contains(old, seen)) return;
  std::erase_if(spoilt_, [&](const Rect &old) { return contains(seen, old); });
  spoilt_.push_back(seen);
  if (spoilt_.size() > kMostRects) spoilt_ = {around(spoilt_)};
}

// A window that covers a monitor with nothing on top needs none of this: games
// and films go to the screen directly.
void Compositor::choose_direct() {
  check_direct_ = false;
  Window *found = nullptr;
  for (auto w = windows_.rbegin(); w != windows_.rend(); ++w) {
    if (!w->mapped || empty(intersect(w->rect, {0, 0, screen_.w, screen_.h}))) continue;
    const bool covers = std::ranges::any_of(monitors_, [&](const Rect &m) { return m == w->rect; });
    if (covers && w->solid() && w->radius == 0) found = &*w;
    break;
  }
  // The desktop is one as well when no window is open; it changes nothing.
  const xcb_window_t id = found ? found->id : xcb_window_t{XCB_WINDOW_NONE};
  if (id != direct_) show_directly(found);
}

void Compositor::show_directly(Window *w) {
  if (const auto old = find(direct_); old != windows_.end()) {
    old->direct = false;
    xcb_composite_redirect_window(x_, old->id, XCB_COMPOSITE_REDIRECT_MANUAL);
    drop_picture(*old);
    spoil(old->rect);
  }
  direct_ = w ? w->id : xcb_window_t{XCB_WINDOW_NONE};
  // The overlay window, which is above all, gets a hole where it is.
  xcb_rectangle_t all = to_xcb(Rect{0, 0, screen_.w, screen_.h});
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                       overlay_, 0, 0, 1, &all);
  if (!w) return;
  w->direct = true;
  drop_picture(*w);
  // The hole first: what is covered while the server copies the window back is lost.
  const xcb_rectangle_t hole = to_xcb(w->rect);
  xcb_shape_rectangles(x_, XCB_SHAPE_SO_SUBTRACT, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                       overlay_, 0, 0, 1, &hole);
  xcb_composite_unredirect_window(x_, w->id, XCB_COMPOSITE_REDIRECT_MANUAL);
}

void Compositor::paint() {
  if (check_direct_) choose_direct();
  // From now on new damage is reported again; what came before is drawn below.
  for (Window &w : windows_)
    if (std::exchange(w.damaged, false)) xcb_damage_subtract(x_, w.damage, XCB_NONE, XCB_NONE);

  const Rect all = around(spoilt_);
  // What is below a window that hides everything needs no drawing.
  auto first = windows_.end();
  bool covered = false;
  while (first != windows_.begin() && !covered) {
    --first;
    Rect inner = first->rect;  // without its corners
    inner.y += first->radius;
    inner.h -= 2 * first->radius;
    covered = first->mapped && first->solid() && contains(inner, all) && ready(*first);
  }
  clip(spoilt_);
  if (!covered) {
    const xcb_rectangle_t whole = to_xcb(all);
    xcb_render_fill_rectangles(x_, XCB_RENDER_PICT_OP_SRC, canvas_, {0, 0, 0, 0xffff}, 1, &whole);
  }
  for (auto w = first; w != windows_.end(); ++w) {
    if (!w->mapped || w->direct || empty(intersect(extents(*w), all))) continue;
    if (!ready(*w)) continue;
    if (w->shadow > 0) paint_shadow(*w);
    if (!empty(intersect(w->rect, all))) paint_window(*w);
  }
  present();
}

void Compositor::clip(const std::vector<Rect> &rects) {
  const std::vector<xcb_rectangle_t> list = to_xcb(rects);
  xcb_render_set_picture_clip_rectangles(x_, canvas_, 0, 0, static_cast<std::uint32_t>(list.size()),
                                         list.data());
}

void Compositor::paint_window(Window &w) {
  if (w.shaped) {
    std::vector<Rect> visible;
    for (const Rect &part : w.shape)
      for (const Rect &r : spoilt_)
        if (const Rect both = intersect({w.rect.x + part.x, w.rect.y + part.y, part.w, part.h}, r); !empty(both))
          visible.push_back(both);
    if (visible.empty()) return;
    clip(visible);
  }
  if (!w.mask && (w.radius > 0 || w.opacity != kOpaque)) make_mask(w);
  const bool over = w.alpha || w.mask;
  xcb_render_composite(x_, over ? XCB_RENDER_PICT_OP_OVER : XCB_RENDER_PICT_OP_SRC, w.picture, w.mask,
                       canvas_, 0, 0, 0, 0, s16(w.rect.x), s16(w.rect.y), u16(w.rect.w), u16(w.rect.h));
  if (w.shaped) clip(spoilt_);
  else if (w.line_width > 0) paint_line(w);
}

std::vector<std::uint8_t> Compositor::four_corners(const std::vector<std::uint8_t> &corner, int radius) {
  const auto size = static_cast<std::size_t>(radius);
  std::vector<std::uint8_t> out;
  for (std::size_t y = 0; y < 2 * size; ++y)
    for (std::size_t x = 0; x < 2 * size; ++x)
      out.push_back(corner[std::min(y, 2 * size - 1 - y) * size + std::min(x, 2 * size - 1 - x)]);
  return out;
}

// Around the corners, where the program's own window lies over the frame's line.
void Compositor::paint_line(const Window &w) {
  const int radius = w.radius;
  if (2 * radius > w.rect.w || 2 * radius > w.rect.h) return;
  const auto [it, is_new] = lines_.try_emplace({radius, w.line_width});
  if (is_new) it->second = make_alpha(2 * radius, 2 * radius, four_corners(corner_line(radius, w.line_width), radius), false);
  const std::uint32_t alpha = w.opacity >> 16;
  const auto part = [&](int shift) {
    constexpr std::uint32_t kMost = 0xFF, kToWide = 257;  // from 8 bits to 16
    return static_cast<std::uint16_t>((w.line >> shift & kMost) * kToWide * alpha / 0xFFFF);
  };
  const xcb_render_picture_t colour = xcb_generate_id(x_);
  xcb_render_create_solid_fill(x_, colour, {part(16), part(8), part(0), static_cast<std::uint16_t>(alpha)});
  for (const bool right : {false, true})
    for (const bool below : {false, true})
      xcb_render_composite(x_, XCB_RENDER_PICT_OP_OVER, colour, it->second, canvas_, 0, 0, s16(right ? radius : 0),
                           s16(below ? radius : 0), s16(right ? w.rect.right() - radius : w.rect.x),
                           s16(below ? w.rect.bottom() - radius : w.rect.y), u16(radius), u16(radius));
  xcb_render_free_picture(x_, colour);
}

// What is around a window: a shadow must not be seen through the window itself.
std::vector<Rect> Compositor::outside(const Window &w) {
  const Rect all = extents(w), &r = w.rect;
  std::vector<Rect> out{{all.x, all.y, all.w, r.y - all.y},
                        {all.x, r.bottom(), all.w, all.bottom() - r.bottom()},
                        {all.x, r.y, r.x - all.x, r.h},
                        {r.right(), r.y, all.right() - r.right(), r.h}};
  const int radius = std::min({w.radius, r.w / 2, r.h / 2});
  for (int row = 0; row < radius; ++row) {  // beside the round corners
    const double up = radius - row - 0.5;
    const int gap = static_cast<int>(std::ceil(radius - std::sqrt(radius * radius - up * up)));
    for (const int y : {r.y + row, r.bottom() - 1 - row}) {
      out.push_back({r.x, y, gap, 1});
      out.push_back({r.right() - gap, y, gap, 1});
    }
  }
  return out;
}

void Compositor::paint_shadow(const Window &w) {
  if (!w.shaped) {
    std::vector<Rect> visible;
    for (const Rect &part : outside(w))
      for (const Rect &r : spoilt_)
        if (const Rect both = intersect(part, r); !empty(both)) visible.push_back(both);
    if (visible.empty()) return;
    clip(visible);
  }
  const Shadow &s = shadow(w.shadow);
  const int side = 2 * s.reach;  // of a corner, half of it outside of the window
  Rect r = extents(w);
  r.y += shadow_kind(w.shadow).drop;
  r.h -= shadow_kind(w.shadow).drop;
  // In a small window the corners meet in the middle.
  const int left = std::min(side, r.w / 2), right = std::min(side, r.w - left);
  const int top = std::min(side, r.h / 2), bottom = std::min(side, r.h - top);
  const auto put = [&](xcb_render_picture_t mask, int mask_x, int mask_y, const Rect &to) {
    if (empty(to)) return;
    xcb_render_composite(x_, XCB_RENDER_PICT_OP_OVER, black_, mask, canvas_, 0, 0, s16(mask_x), s16(mask_y),
                         s16(to.x), s16(to.y), u16(to.w), u16(to.h));
  };
  put(s.corners, 0, 0, {r.x, r.y, left, top});
  put(s.corners, 2 * side - right, 0, {r.right() - right, r.y, right, top});
  put(s.corners, 0, 2 * side - bottom, {r.x, r.bottom() - bottom, left, bottom});
  put(s.corners, 2 * side - right, 2 * side - bottom, {r.right() - right, r.bottom() - bottom, right, bottom});
  put(s.top, 0, 0, {r.x + left, r.y, r.w - left - right, top});
  put(s.bottom, 0, side - bottom, {r.x + left, r.bottom() - bottom, r.w - left - right, bottom});
  put(s.left, 0, 0, {r.x, r.y + top, left, r.h - top - bottom});
  put(s.right, side - right, 0, {r.right() - right, r.y + top, right, r.h - top - bottom});
  if (!w.shaped) clip(spoilt_);
}

const Compositor::Shadow &Compositor::shadow(int level) {
  if (const auto it = shadows_.find(level); it != shadows_.end()) return it->second;
  const ShadowKind &kind = shadow_kind(level);
  std::vector<double> edge = shadow_profile(kind);
  const auto alpha = [&](double much) { return static_cast<std::uint8_t>(255 * kind.darkness * much + 0.5); };
  const int side = static_cast<int>(edge.size());
  Shadow s;
  s.reach = shadow_reach(kind);
  std::vector<std::uint8_t> rising, falling, corners;
  for (const double much : edge) rising.push_back(alpha(much));
  falling.assign(rising.rbegin(), rising.rend());
  s.top = make_alpha(1, side, rising, true);
  s.bottom = make_alpha(1, side, falling, true);
  s.left = make_alpha(side, 1, rising, true);
  s.right = make_alpha(side, 1, falling, true);
  std::vector<double> both = edge;
  both.insert(both.end(), edge.rbegin(), edge.rend());
  for (const double down : both)
    for (const double across : both) corners.push_back(alpha(down * across));
  s.corners = make_alpha(2 * side, 2 * side, corners, false);
  return shadows_.emplace(level, s).first->second;
}

void Compositor::make_mask(Window &w) {
  const auto alpha = static_cast<std::uint16_t>(w.opacity >> 16);
  const xcb_pixmap_t pixmap = xcb_generate_id(x_);
  xcb_create_pixmap(x_, kAlphaDepth, pixmap, x_.root(), u16(w.rect.w), u16(w.rect.h));
  w.mask = xcb_generate_id(x_);
  xcb_render_create_picture(x_, w.mask, pixmap, alpha_format_, 0, nullptr);
  const xcb_rectangle_t whole{0, 0, u16(w.rect.w), u16(w.rect.h)};
  xcb_render_fill_rectangles(x_, XCB_RENDER_PICT_OP_SRC, w.mask, {0, 0, 0, alpha}, 1, &whole);
  const int radius = std::min({w.radius, w.rect.w / 2, w.rect.h / 2});
  if (radius > 0) {
    std::vector<std::uint8_t> corner = corner_coverage(radius);
    for (std::uint8_t &value : corner) value = static_cast<std::uint8_t>(value * (alpha / 257) / 255);
    const auto size = static_cast<std::size_t>(radius);
    std::vector<std::uint8_t> turned(corner.size());
    for (const bool right : {false, true})
      for (const bool below : {false, true}) {
        for (std::size_t y = 0; y < size; ++y)
          for (std::size_t x = 0; x < size; ++x)
            turned[y * size + x] = corner[(below ? size - 1 - y : y) * size + (right ? size - 1 - x : x)];
        put_alpha(pixmap, right ? w.rect.w - radius : 0, below ? w.rect.h - radius : 0, radius, radius, turned);
      }
  }
  xcb_free_pixmap(x_, pixmap);  // the picture keeps it
}

xcb_render_picture_t Compositor::make_alpha(int width, int height,
                                            const std::vector<std::uint8_t> &values, bool repeat) {
  const xcb_pixmap_t pixmap = xcb_generate_id(x_);
  xcb_create_pixmap(x_, kAlphaDepth, pixmap, x_.root(), u16(width), u16(height));
  put_alpha(pixmap, 0, 0, width, height, values);
  const xcb_render_picture_t picture = xcb_generate_id(x_);
  const std::uint32_t how = repeat ? XCB_RENDER_REPEAT_NORMAL : XCB_RENDER_REPEAT_NONE;
  xcb_render_create_picture(x_, picture, pixmap, alpha_format_, XCB_RENDER_CP_REPEAT, &how);
  xcb_free_pixmap(x_, pixmap);
  return picture;
}

void Compositor::put_alpha(xcb_pixmap_t pixmap, int x, int y, int width, int height,
                           const std::vector<std::uint8_t> &values) {
  // Lines of an image are as long as the server wants them.
  const xcb_setup_t *setup = xcb_get_setup(x_);
  std::size_t pad = 4;
  for (auto it = xcb_setup_pixmap_formats_iterator(setup); it.rem; xcb_format_next(&it))
    if (it.data->depth == kAlphaDepth) pad = std::max<std::size_t>(it.data->scanline_pad / 8, 1);
  const auto wide = static_cast<std::size_t>(width), high = static_cast<std::size_t>(height);
  const std::size_t stride = (wide + pad - 1) / pad * pad;
  std::vector<std::uint8_t> lines(stride * high);
  for (std::size_t line = 0; line < high; ++line)
    std::copy_n(values.begin() + static_cast<std::ptrdiff_t>(line * wide), wide,
                lines.begin() + static_cast<std::ptrdiff_t>(line * stride));
  const xcb_gcontext_t gc = xcb_generate_id(x_);
  xcb_create_gc(x_, gc, pixmap, 0, nullptr);
  xcb_put_image(x_, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, gc, u16(width), u16(height), s16(x), s16(y), 0,
                kAlphaDepth, static_cast<std::uint32_t>(lines.size()), lines.data());
  xcb_free_gc(x_, gc);
}

void Compositor::present() {
  const std::vector<xcb_rectangle_t> rects = to_xcb(spoilt_);
  const xcb_xfixes_region_t changed = xcb_generate_id(x_);
  xcb_xfixes_create_region(x_, changed, static_cast<std::uint32_t>(rects.size()), rects.data());
  // Copied, not flipped: the buffer has to keep the parts that didn't change.
  xcb_present_pixmap(x_, overlay_, buffer_, ++serial_, XCB_NONE, changed, 0, 0, XCB_NONE, XCB_NONE,
                     XCB_NONE, XCB_PRESENT_OPTION_COPY, 0, 0, 0, 0, nullptr);
  xcb_xfixes_destroy_region(x_, changed);
  spoilt_.clear();
  idle_ = shown_ = false;
  sent_ = std::chrono::steady_clock::now();
}

}  // namespace nexowm
