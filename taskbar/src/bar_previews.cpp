// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// When the pictures of a program's windows come beside the taskbar, and when they go.
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

#include <algorithm>

#include "bar.hpp"

namespace nde {

namespace {

constexpr double kUntilShown = 0.4;  // seconds with the pointer on a button
constexpr int kFromEdge = 8;          // of the screen, to the pictures
constexpr double kLook = 0.1;        // between two looks where the pointer is
constexpr int kLinger = 4;           // so many looks, for the way from the button to the pictures

}  // namespace

// Asks the X server: when a game covers the bar, or takes the pointer, nobody tells the bar that
// the pointer has left it.
bool Bar::is_under_pointer() const {
  const Window root = RootWindow(n_display, n_screen);
  Window none = None, top = None;
  int x = 0, y = 0;
  unsigned buttons = 0;
  if (!XQueryPointer(n_display, root, &none, &top, &x, &y, &x, &y, &buttons) || top == None) return false;
  // The window manager may have put a frame around the bar.
  for (Window w = n_xid(this); w != None && w != root;) {
    if (w == top) return true;
    Window parent = None, *children = nullptr;
    unsigned count = 0;
    if (!XQueryTree(n_display, w, &none, &parent, &children, &count)) return false;
    if (children) XFree(children);
    w = parent;
  }
  return false;
}

TaskButton *Bar::button_of(const std::string &key) const {
  const auto it = std::ranges::find(buttons_, key, &TaskButton::key);
  return it == buttons_.end() ? nullptr : *it;
}

void Bar::hovered(TaskButton &button, bool on) {
  if (!on) {
    if (hovered_ == button.key) hovered_.clear();
    return;
  }
  hovered_ = button.key;
  if (menu_open_ || Ntk::pushed()) return;
  const bool there = previews_ && previews_->shown();
  if (there && !button.windows.empty()) {  // from one to the next at once
    show_previews(button);
    return;
  }
  if (there) return hide_previews();
  Ntk::remove_timeout(on_hover, this);
  Ntk::add_timeout(kUntilShown, on_hover, this);
}

void Bar::on_hover(void *data) {
  auto *self = static_cast<Bar *>(data);
  TaskButton *button = self->button_of(self->hovered_);
  if (button && !button->windows.empty() && !self->menu_open_ && !Ntk::pushed() && self->is_under_pointer()) self->show_previews(*button);
}

bool Bar::show_previews(TaskButton &button) {
  Ntk::remove_timeout(on_hover, this);
  const Rect room = place_.rest(screen_rect(), work_area());
  if (button.windows.size() > Previews::most(room.w, room.h, place_.vertical())) {
    hide_previews();
    return false;
  }
  if (!previews_) {
    N_Group::current(nullptr);
    previews_ = std::make_unique<Previews>(Previews::Host{
        .picture = [this](xcb_window_t w, int width, int height) { return tasks_.picture(w, width, height); },
        .activate = [this](xcb_window_t w) {
          tasks_.activate(w);
          hide_previews();
        },
        .close = [this](xcb_window_t w) { tasks_.close(w); }});  // update() takes it out of here
  }
  previews_of_ = button.key;
  previews_->screen_num(screen_num());
  previews_->set(button.windows, tasks_.active(), button.image(), button.title, place_.vertical());
  // In the middle of the button, as far as there is room.
  Rect at{x_root() + button.x(), y_root() + button.y(), button.w(), button.h()};
  if (place_.vertical()) at.y = std::max(at.y + (button.h() - previews_->h()) / 2, room.y + kFromEdge);
  else at.x = std::max(at.x + (button.w() - previews_->w()) / 2, room.x + kFromEdge);
  const Rect r = place_.beside(at, previews_->w(), previews_->h(), screen_rect(), work_area());
  previews_->position(r.x, r.y);
  previews_->present();
  preview_lingers_ = kLinger;
  Ntk::remove_timeout(on_preview, this);
  Ntk::add_timeout(kLook, on_preview, this);
  return true;
}

void Bar::hide_previews() {
  Ntk::remove_timeout(on_hover, this);
  Ntk::remove_timeout(on_preview, this);
  previews_of_.clear();
  if (previews_) previews_->hide();
}

void Bar::on_preview(void *data) {
  auto *self = static_cast<Bar *>(data);
  if (self->previews_->under_pointer() || (self->hovered_ == self->previews_of_ && self->is_under_pointer())) self->preview_lingers_ = kLinger;
  else if (--self->preview_lingers_ <= 0) return self->hide_previews();
  Ntk::repeat_timeout(kLook, on_preview, data);
}

// After the windows have changed.
void Bar::refresh_previews() {
  if (previews_of_.empty()) return;
  TaskButton *button = button_of(previews_of_);
  if (button && previews_->shows(button->windows, tasks_.active())) return;
  if (button && !button->windows.empty()) show_previews(*button);
  else hide_previews();
}

}  // namespace nde
