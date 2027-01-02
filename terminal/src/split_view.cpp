// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "split_view.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

namespace nexo {

SplitView::SplitView(int x, int y, int w, int h, const Options &options, Host host)
    : N_Group(x, y, w, h), options_(options), host_(std::move(host)) {
  end();
  resizable(nullptr);
  chosen_ = new_screen();
  chosen_->show();
}

Screen *SplitView::new_screen() {
  N_Group *const before = N_Group::current();
  N_Group::current(nullptr);
  auto *screen = new Screen(x(), y(), w(), h(), options_,
                            {.shortcut = host_.shortcut, .menu = host_.menu, .open = host_.open,
                             .focused = [this](const Screen *which) { focused(which); }, .may_paste = host_.may_paste});
  N_Group::current(before);
  screen->hide();
  screen->set_behind(behind_);
  add(screen);
  screens_.push_back(screen);
  return screen;
}

Screen *SplitView::screen_of(const Session &session) const {
  const auto found = std::ranges::find(screens_, &session, &Screen::session);
  return found == screens_.end() ? nullptr : *found;
}

void SplitView::show_page(TabPage *page) {
  page_ = page;
  dragged_ = -1;
  if (page) return lay_out();
  for (Screen *screen : screens_) screen->show_session(nullptr);
}

void SplitView::lay_out() {
  if (!page_) {
    chosen_->resize(x(), y(), w(), h());
    return;
  }
  laying_out_ = true;  // the keyboard may go from one to another meanwhile
  const std::vector<Splits::Part> parts = page_->maximised
                                              ? std::vector<Splits::Part>{{page_->chosen, area()}}
                                              : page_->splits.parts(area());
  // A terminal stays where it is, the others get what is free.
  std::vector<Screen *> used, idle = screens_;
  for (const Splits::Part &part : parts) {
    Screen *screen = screen_of(*page_->sessions.at(part.terminal));
    used.push_back(screen);
    std::erase(idle, screen);
  }
  for (Screen *&screen : used) {
    if (screen) continue;
    if (idle.empty()) {
      screen = new_screen();
    } else {
      screen = idle.back();
      idle.pop_back();
    }
  }
  for (Screen *screen : idle) {
    screen->show_session(nullptr);
    screen->hide();
  }
  for (std::size_t i = 0; i < parts.size(); ++i) {
    Session *const session = page_->sessions.at(parts[i].terminal).get();
    const Area &a = parts[i].area;
    const bool chosen = parts[i].terminal == page_->chosen;
    used[i]->resize(a.x, a.y, std::max(a.w, 1), std::max(a.h, 1));
    used[i]->show();
    if (used[i]->session() != session) used[i]->show_session(session);
    used[i]->set_aside(!chosen);
    if (chosen) chosen_ = used[i];
  }
  laying_out_ = false;
  redraw();
}

void SplitView::focused(const Screen *screen) {
  if (laying_out_ || !page_ || screen == chosen_) return;
  for (const auto &[id, session] : page_->sessions) {
    if (session.get() != screen->session()) continue;
    page_->chosen = id;
    lay_out();
    host_.chosen();
    return;
  }
}

void SplitView::options_changed() {
  for (Screen *screen : screens_) screen->options_changed();
}

void SplitView::set_behind(const vt::ImagePtr &picture) {
  behind_ = picture;
  for (Screen *screen : screens_) screen->set_behind(picture);
}

void SplitView::resize(int x, int y, int w, int h) {
  N_Widget::resize(x, y, w, h);  // the group would move its parts by itself
  lay_out();
}

int SplitView::border_at_pointer() const {
  if (!page_ || page_->maximised) return -1;
  const std::vector<Splits::Border> borders = page_->splits.borders(area());
  for (std::size_t i = 0; i < borders.size(); ++i) {
    const Area &a = borders[i].area;
    if (Ntk::event_inside(a.x, a.y, a.w, a.h)) return static_cast<int>(i);
  }
  return -1;
}

int SplitView::handle(int event) {
  const auto borders = [this] { return page_->splits.borders(area()); };
  switch (event) {
    case NTK_ENTER:
    case NTK_MOVE: {
      const int border = border_at_pointer();
      if (border < 0) break;
      window()->cursor(borders()[static_cast<std::size_t>(border)].below ? NTK_CURSOR_NS : NTK_CURSOR_WE);
      return 1;
    }
    case NTK_LEAVE: window()->cursor(NTK_CURSOR_DEFAULT); break;
    case NTK_PUSH: {
      dragged_ = border_at_pointer();
      if (dragged_ < 0) break;
      const Splits::Border border = borders()[static_cast<std::size_t>(dragged_)];
      drag_offset_ = border.below ? Ntk::event_y() - border.area.y : Ntk::event_x() - border.area.x;
      return 1;
    }
    case NTK_DRAG: {
      if (dragged_ < 0 || !page_) break;
      const auto at = static_cast<std::size_t>(dragged_);
      page_->splits.drag(at, (borders().at(at).below ? Ntk::event_y() : Ntk::event_x()) - drag_offset_, area());
      lay_out();
      return 1;
    }
    case NTK_RELEASE:
      if (dragged_ < 0) break;
      dragged_ = -1;
      for (Screen *screen : screens_) screen->settle();
      return 1;
    default: break;
  }
  return N_Group::handle(event);
}

void SplitView::draw() {
  if (page_ && !page_->maximised)
    for (const Splits::Border &border : page_->splits.borders(area()))
      n_rectf(border.area.x, border.area.y, border.area.w, border.area.h, N_Relief::color(RELIEF_GROUND));
  draw_children();
}

}  // namespace nexo
