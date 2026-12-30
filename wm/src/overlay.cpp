// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Windows of our own: frames, the window switcher, the notice about the server.
#include <cairo-xcb.h>

#include <algorithm>
#include <functional>

#include "i18n.hpp"
#include "wm.hpp"

namespace nexowm {

namespace {

struct SurfaceDeleter {
  void operator()(cairo_surface_t *s) const noexcept { cairo_surface_destroy(s); }
};
struct ContextDeleter {
  void operator()(cairo_t *cr) const noexcept { cairo_destroy(cr); }
};
using Surface = std::unique_ptr<cairo_surface_t, SurfaceDeleter>;
using Context = std::unique_ptr<cairo_t, ContextDeleter>;

constexpr std::uint32_t kRgb = 0x00FFFFFF;

}  // namespace

void Wm::paint(xcb_drawable_t target, xcb_visualid_t visual_id, Size size,
               const std::function<void(cairo_t *)> &draw_contents) {
  xcb_visualtype_t *visual = x_.find_visual(visual_id);
  if (!visual) return;
  const Surface surface(cairo_xcb_surface_create(x_, target, visual, size.w, size.h));
  const Context cr(cairo_create(surface.get()));
  // Drawn aside first, so half-finished pictures never show.
  cairo_push_group(cr.get());
  draw_contents(cr.get());
  cairo_pop_group_to_source(cr.get());
  cairo_set_operator(cr.get(), CAIRO_OPERATOR_SOURCE);
  cairo_paint(cr.get());
  cairo_surface_flush(surface.get());
}

FrameLook Wm::look_of(const Client &c) const {
  FrameLook look;
  look.width = c.frame_rect.w;
  look.height = c.frame_rect.h;
  look.title = c.title;
  if (c.hangs) {
    // TRANSLATORS: after the title of a window whose program doesn't answer
    look.title += " " + std::string(_("(not responding: close it again to end it)"));
  }
  look.sandbox = c.sandbox;
  look.icon = c.icon;
  look.active = active_ == &c;
  look.urgent = c.urgent;
  look.rounded = c.is_floating();
  look.maximized = c.maximized();
  look.can_minimize = c.type != WindowType::Dialog;
  look.can_maximize = c.resizable() && c.type != WindowType::Dialog;
  look.hover = c.hover;
  look.pressed = c.pressed;
  return look;
}

void Wm::draw(Client &c) {
  c.needs_redraw = false;
  write_look(c);  // it may have become the one in use, or no longer be it
  if (!c.decorated()) return;
  const FrameLook look = look_of(c);
  paint(c.frame, c.visual, {look.width, style_.title_height},
        [&](cairo_t *cr) { draw_title_bar(cr, style_, look); });
  xcb_visualtype_t *visual = x_.find_visual(c.visual);
  if (!visual) return;
  const Surface surface(
      cairo_xcb_surface_create(x_, c.frame, visual, look.width, look.height));
  const Context cr(cairo_create(surface.get()));
  draw_edges(cr.get(), style_, look);
  cairo_surface_flush(surface.get());
}

xcb_window_t Wm::create_overlay(const Rect &r, std::uint32_t background) {
  const xcb_window_t w = xcb_generate_id(x_);
  const std::uint32_t values[] = {background & kRgb, 1,
                                  XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_BUTTON_PRESS};
  xcb_create_window(x_, XCB_COPY_FROM_PARENT, w, x_.root(), static_cast<std::int16_t>(r.x),
                    static_cast<std::int16_t>(r.y), static_cast<std::uint16_t>(r.w),
                    static_cast<std::uint16_t>(r.h), 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                    x_.screen()->root_visual,
                    XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
  return w;
}

void Wm::begin_switch(const Binding &binding, int step) {
  Switch s;
  // Shift only tells the direction; the other keys keep the list open.
  s.modifiers = static_cast<std::uint16_t>(binding.modifiers & ~XCB_MOD_MASK_SHIFT);
  for (Client *c : recent_)
    if (!c->is_furniture() && !c->skip_taskbar && c->type != WindowType::Notification &&
        c->type != WindowType::Splash &&
        (c->workspace == workspace_ || c->workspace == kAllWorkspaces))
      s.clients.push_back(c);
  if (s.clients.empty()) return;

  const Reply<xcb_grab_keyboard_reply_t> grab(xcb_grab_keyboard_reply(
      x_,
      xcb_grab_keyboard(x_, 0, x_.root(), XCB_CURRENT_TIME, XCB_GRAB_MODE_ASYNC,
                        XCB_GRAB_MODE_ASYNC),
      nullptr));
  if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS) return;
  // With no window active the first one in the list is already the next one.
  const bool from_active = s.clients.front() == active_;
  switch_ = std::move(s);
  if (from_active || step < 0) step_switch(step);
  else show_switcher();

  // A quick tap: the keys were let go before the grab.
  const Reply<xcb_query_pointer_reply_t> pointer(
      xcb_query_pointer_reply(x_, xcb_query_pointer(x_, x_.root()), nullptr));
  if (!pointer || (pointer->mask & switch_->modifiers) == 0) end_switch(true);
}

void Wm::step_switch(int step) {
  const std::size_t n = switch_->clients.size();
  switch_->selected = (switch_->selected + (step > 0 ? 1 : n - 1)) % n;
  show_switcher();
}

void Wm::end_switch(bool accept) {
  const Switch s = std::move(*switch_);
  switch_.reset();
  if (s.window != XCB_WINDOW_NONE) xcb_destroy_window(x_, s.window);
  xcb_ungrab_keyboard(x_, XCB_CURRENT_TIME);
  if (accept && s.selected < s.clients.size()) activate(*s.clients[s.selected]);
}

void Wm::show_switcher() {
  const std::size_t monitor = active_ ? monitor_of(*active_) : 0;
  const Rect &wa = workareas_[monitor];
  const Size size = switcher_size(style_, switch_->clients.size());
  const Rect r{wa.x + (wa.w - size.w) / 2, std::max(wa.y, wa.y + (wa.h - size.h) / 2), size.w,
               std::min(size.h, kMaxCoordinate)};
  if (switch_->window == XCB_WINDOW_NONE) {
    switch_->window = create_overlay(r, style_.colors.plane);
    xcb_map_window(x_, switch_->window);
  } else {
    const std::uint32_t values[] = {
        static_cast<std::uint32_t>(r.x), static_cast<std::uint32_t>(r.y),
        static_cast<std::uint32_t>(r.w), static_cast<std::uint32_t>(r.h)};
    xcb_configure_window(x_, switch_->window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT,
                         values);
  }
  round_overlay(switch_->window, {r.w, r.h});
  draw_switcher_window();
}

void Wm::draw_switcher_window() {
  std::vector<SwitcherRow> rows;
  for (const Client *c : switch_->clients) rows.push_back({c->title, c->sandbox, c->minimized, c->icon});
  paint(switch_->window, x_.screen()->root_visual, switcher_size(style_, rows.size()),
        [&](cairo_t *cr) { draw_switcher(cr, style_, rows, switch_->selected); });
}

// Messages are white in every theme, like the desktop's notifications.
Style Wm::notice_style() const {
  Config light = config_;
  light.theme = ThemeName::Light;
  return make_style(light, style_.scale);
}

void Wm::show_server_notice() {
  const Style style = notice_style();
  Notice n;
  n.title = _("This session runs on the X.Org Server");
  n.body = _("NDE works on it, but does not recommend it: it gets fewer security fixes than "
             "XPrism and XLibre. Please consider switching to one of them.\n\n"
             "Click to close.");
  xcb_visualtype_t *visual = x_.find_visual(x_.screen()->root_visual);
  if (!visual) return;
  {
    const Surface probe(cairo_xcb_surface_create(x_, x_.root(), visual, 1, 1));
    const Context cr(cairo_create(probe.get()));
    n.size = notice_size(cr.get(), style, n.title, n.body);
  }
  n.window = create_overlay(notice_rect(n.size), style.colors.plane);
  round_overlay(n.window, n.size);
  xcb_map_window(x_, n.window);
  notice_ = std::move(n);
  stack_dirty_ = true;
}

// The top right corner belongs to the desktop's notifications.
Rect Wm::notice_rect(Size size) const {
  const Rect &wa = workareas_.front();
  const int margin = style_.px(16);
  return {wa.right() - size.w - margin, wa.bottom() - size.h - margin, size.w, size.h};
}

// Panels usually start after us, and take their place then.
void Wm::move_notice() {
  if (!notice_) return;
  const Rect r = notice_rect(notice_->size);
  const std::uint32_t values[] = {static_cast<std::uint32_t>(r.x),
                                  static_cast<std::uint32_t>(r.y)};
  xcb_configure_window(x_, notice_->window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, values);
}

void Wm::draw_notice_window() {
  paint(notice_->window, x_.screen()->root_visual, notice_->size, [&](cairo_t *cr) {
    draw_notice(cr, notice_style(), notice_->size, notice_->title, notice_->body);
  });
}

void Wm::close_notice() {
  if (!notice_) return;
  xcb_destroy_window(x_, notice_->window);
  notice_.reset();
  stack_dirty_ = true;
}

}  // namespace nexowm
