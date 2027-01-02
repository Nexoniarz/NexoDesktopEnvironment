// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The menu of a window: what can be done with it, by pointer and by keyboard.
#include <cairo-xcb.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "wm.hpp"

namespace nexowm {

std::vector<MenuEntry> Wm::menu_entries(const Client &c) const {
  const bool dialog = c.type == WindowType::Dialog;
  const bool many = workspace_count_ > 1 && c.workspace != kAllWorkspaces;
  std::vector<MenuEntry> entries{
      {.label = _("Minimize"), .action = "minimize", .enabled = !dialog},
      {.label = _("Maximize"), .action = "maximize", .checked = c.maximized(), .enabled = c.resizable() && !dialog},
      {.label = _("Full screen"), .action = "fullscreen", .checked = c.fullscreen},
      {.label = _("Move with the arrow keys"), .action = "move", .enabled = !c.fullscreen, .gap = true},
      {.label = _("Resize with the arrow keys"), .action = "resize", .enabled = !c.fullscreen && c.resizable()},
      {.label = _("Above all others"), .action = "above", .checked = c.above, .gap = true},
      {.label = _("On all workspaces"), .action = "sticky", .checked = c.workspace == kAllWorkspaces},
      {.label = _("To the previous workspace"), .action = "move-to-workspace-previous", .enabled = many},
      {.label = _("To the next workspace"), .action = "move-to-workspace-next", .enabled = many},
      {.label = _("Close"), .action = "close", .gap = true}};
  for (MenuEntry &entry : entries) {
    const auto it = std::ranges::find(config_.keys, entry.action, [](const auto &key) { return key.second; });
    if (it != config_.keys.end()) entry.keys = it->first;
  }
  return entries;
}

bool Wm::grab_keyboard() {
  const Reply<xcb_grab_keyboard_reply_t> grab(xcb_grab_keyboard_reply(
      x_, xcb_grab_keyboard(x_, 0, x_.root(), XCB_CURRENT_TIME, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC), nullptr));
  return grab && grab->status == XCB_GRAB_STATUS_SUCCESS;
}

void Wm::open_menu(Client &c, int x, int y) {
  if (menu_ || drag_ || switch_ || c.is_furniture()) return;
  xcb_visualtype_t *visual = x_.find_visual(x_.screen()->root_visual);
  if (!visual) return;
  Menu m;
  m.client = &c;
  m.entries = menu_entries(c);
  {
    const std::unique_ptr<cairo_surface_t, SurfaceDeleter> probe(cairo_xcb_surface_create(x_, x_.root(), visual, 1, 1));
    cairo_t *cr = cairo_create(probe.get());
    m.rect = {x, y, 0, 0};
    const Size size = menu_size(cr, style_, m.entries);
    cairo_destroy(cr);
    m.rect.w = size.w;
    m.rect.h = size.h;
  }
  m.rect = fit_inside(m.rect, workareas_[monitor_for({x, y, 1, 1}, monitors_)]);
  // Without both, a click beside it or Escape would go elsewhere, and it would stay.
  if (!grab_pointer(false)) return;
  if (!grab_keyboard()) {
    xcb_ungrab_pointer(x_, XCB_CURRENT_TIME);
    return;
  }
  m.window = create_overlay(m.rect, style_.colors.plane);
  round_overlay(m.window, {m.rect.w, m.rect.h});
  xcb_map_window(x_, m.window);
  menu_ = std::move(m);
  stack_dirty_ = true;
  draw_menu_window();
}

// Below the title bar, or in the corner of a window that has none of ours.
void Wm::open_menu_by_key(Client &c) { open_menu(c, c.client_rect.x, c.client_rect.y); }

void Wm::close_menu() {
  if (!menu_) return;
  xcb_destroy_window(x_, menu_->window);
  menu_.reset();
  stack_dirty_ = true;
  xcb_ungrab_pointer(x_, XCB_CURRENT_TIME);
  xcb_ungrab_keyboard(x_, XCB_CURRENT_TIME);
}

void Wm::draw_menu_window() {
  paint(menu_->window, x_.screen()->root_visual, {menu_->rect.w, menu_->rect.h},
        [&](cairo_t *cr) { draw_menu(cr, style_, {menu_->rect.w, menu_->rect.h}, menu_->entries, menu_->selected); });
}

void Wm::select_in_menu(std::optional<std::size_t> entry) {
  if (entry == menu_->selected) return;
  menu_->selected = entry;
  draw_menu_window();
}

// To the next one that can be used, and around the ends.
void Wm::step_menu(int step) {
  const std::size_t n = menu_->entries.size();
  std::size_t at = menu_->selected.value_or(step > 0 ? n - 1 : 0);
  for (std::size_t tried = 0; tried < n; ++tried) {
    at = (at + (step > 0 ? 1 : n - 1)) % n;
    if (menu_->entries[at].enabled) return select_in_menu(at);
  }
}

void Wm::run_menu() {
  if (!menu_->selected) return;
  const std::string action = menu_->entries[*menu_->selected].action;
  Client &c = *menu_->client;
  close_menu();
  run_window_action(c, action);
}

void Wm::point_in_menu(int x, int y) {
  const Rect &r = menu_->rect;
  std::optional<std::size_t> entry;
  if (r.contains(x, y)) entry = menu_entry_at(style_, menu_->entries, y - r.y);
  if (entry) menu_->pointed = true;
  // Leaving it with the pointer takes nothing from what the keys have chosen.
  if (entry || menu_->pointed) select_in_menu(entry);
}

void Wm::press_in_menu(const xcb_button_press_event_t &e) {
  if (!menu_->rect.contains(e.root_x, e.root_y)) return close_menu();
  point_in_menu(e.root_x, e.root_y);
}

// Also the end of the press that has opened it, if that was drawn to an entry.
void Wm::release_in_menu(const xcb_button_release_event_t &e) {
  const bool click = e.detail == XCB_BUTTON_INDEX_1 || e.detail == XCB_BUTTON_INDEX_3;
  if (!click || !menu_->pointed || !menu_->rect.contains(e.root_x, e.root_y)) return;
  point_in_menu(e.root_x, e.root_y);
  run_menu();
}

void Wm::key_in_menu(const xcb_key_press_event_t &e) {
  // The key that has opened it closes it, also if it is one that chooses, like Alt+space.
  const Binding *binding = keys_.find(e.detail, e.state);
  if (binding && binding->action == "menu") return close_menu();
  switch (keys_.keysym(e.detail)) {
    case XKB_KEY_Escape: return close_menu();
    case XKB_KEY_Down: return step_menu(1);
    case XKB_KEY_Up: return step_menu(-1);
    case XKB_KEY_Home:
      menu_->selected.reset();
      return step_menu(1);
    case XKB_KEY_End:
      menu_->selected.reset();
      return step_menu(-1);
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
    case XKB_KEY_space: return run_menu();
    default: break;
  }
}

}  // namespace nexowm
