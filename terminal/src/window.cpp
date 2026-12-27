// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "window.hpp"

#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>
#include <X11/Xutil.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "colours.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "look.hpp"
#include "menus.hpp"

namespace nexo {

namespace {

constexpr int kTabs = 40;

TerminalWindow *the_window = nullptr;  // for the news of threads, which may come after it has gone

// The taskbar shows that a window wants to be looked at.
void ask_for_attention(const N_Window &window) {
  const ::Window id = n_xid(&window);
  XWMHints *hints = XGetWMHints(n_display, id);
  if (!hints) hints = XAllocWMHints();
  if (!hints) return;
  hints->flags |= XUrgencyHint;
  XSetWMHints(n_display, id, hints);
  XFree(hints);
}

bool dark_desktop() { return N_Relief::theme() != RELIEF_LIGHT; }

}  // namespace

TerminalWindow::TerminalWindow(Start start)
    : N_Double_Window(800, 520), start_(std::move(start)), settings_([this] { use_desktop_look(); }) {
  options_.load();
  saved_ = options_;
  xclass("nexo-terminal");
  copy_label(start_.title.empty() ? _("Terminal") : start_.title.c_str());
  color(N_Relief::color(RELIEF_GROUND));
  tabs_ = new Tabs(0, 0, w(), kTabs,
                   {.choose = [this](int tab) { show_tab(tab); },
                    .close = [this](int tab) { close_tab(tab, true); },
                    .move = [this](int from, int to) { move_tab(from, to); },
                    .add = [this] { add_tab({}, sessions_[static_cast<std::size_t>(chosen_)]->folder()); }});
  tabs_->hide();
  screen_ = new Screen(0, 0, w(), h(), options_,
                       {.shortcut = [this] { return shortcut(); },
                        .menu = [this](const std::string &link) { show_menu(link); },
                        .open = [this](const std::string &link) { open_link(link); }});
  search_ = new SearchBar(w() - SearchBar::kWidth, 0,
                          {.find = [this](const std::string &text, bool back, bool anew) { return screen_->find(text, back, anew); },
                           .closed = [this] { end_find(); }});
  end();
  int width = 0, height = 0;
  screen_->natural_size(start_.columns, start_.rows, width, height);
  size(width, height);
  resizable(screen_);
  size_range(240, 120);
  callback([](N_Widget *, void *self) { static_cast<TerminalWindow *>(self)->close_window(); }, this);
  the_window = this;
  add_tab(start_.command, start_.folder);
  screen_->take_keyboard();
}

TerminalWindow::~TerminalWindow() {
  the_window = nullptr;
  screen_->show_session(nullptr);
}

// --- tabs

void TerminalWindow::add_tab(const std::vector<std::string> &command, const std::string &folder) {
  try {
    sessions_.push_back(std::make_unique<Session>(command.empty() ? std::vector<std::string>{shell()} : command, folder,
                                                  screen_->size(), options_,
                                                  palette_of(options_.colours, dark_desktop()),
                                                  [] { Ntk::awake(on_news, nullptr); }));
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-terminal: %s\n", error.what());
    if (sessions_.empty()) throw;
    n_alert("%s", _("Another terminal can't be opened."));
    return;
  }
  lay_out();
  show_tab(static_cast<int>(sessions_.size()) - 1);
}

void TerminalWindow::show_tab(int tab) {
  const int count = static_cast<int>(sessions_.size());
  if (count == 0) return;
  chosen_ = (tab % count + count) % count;
  Session &session = *sessions_[static_cast<std::size_t>(chosen_)];
  session.wants_look = false;
  screen_->show_session(&session);
  tabs_changed();
}

void TerminalWindow::move_tab(int from, int to) {
  std::swap(sessions_.at(static_cast<std::size_t>(from)), sessions_.at(static_cast<std::size_t>(to)));
  if (chosen_ == from) chosen_ = to;
  else if (chosen_ == to) chosen_ = from;
  tabs_changed();
}

void TerminalWindow::close_tab(int tab, bool ask) {
  const auto at = static_cast<std::size_t>(tab);
  if (at >= sessions_.size()) return;
  if (ask && sessions_[at]->busy() &&
      n_choice("%s", _("Cancel"), _("Close"), nullptr, _("A program is still running in this terminal. Close it?")) != 1)
    return;
  if (at >= sessions_.size()) return;  // it may have ended meanwhile
  if (sessions_.size() == 1) {
    hide();
    return;
  }
  if (tab == chosen_) screen_->show_session(nullptr);
  sessions_.erase(sessions_.begin() + tab);
  if (chosen_ > tab || chosen_ == static_cast<int>(sessions_.size())) --chosen_;
  lay_out();
  show_tab(chosen_);
}

void TerminalWindow::close_window() {
  const auto busy = std::ranges::count_if(sessions_, [](const auto &session) { return session->busy(); });
  if (busy > 0 && n_choice("%s", _("Cancel"), _("Close"), nullptr,
                           _("Programs are still running in this window. Close it?")) != 1)
    return;
  hide();
}

void TerminalWindow::tabs_changed() {
  std::vector<Tabs::Tab> tabs;
  for (const auto &session : sessions_) {
    tabs.push_back({.title = session->title.empty() ? _("Terminal") : session->title,
                    .wants_look = session->wants_look});
  }
  const std::string &title = start_.title.empty() ? tabs[static_cast<std::size_t>(chosen_)].title : start_.title;
  if (title != shown_title_) {
    shown_title_ = title;
    copy_label(title.c_str());
  }
  if (tabs_->visible()) tabs_->show_tabs(std::move(tabs), chosen_);
}

void TerminalWindow::lay_out() {
  const int top = sessions_.size() > 1 ? kTabs : 0;
  if (top) tabs_->show();
  else tabs_->hide();
  tabs_->resize(0, 0, w(), kTabs);
  screen_->resize(0, top, w(), std::max(h() - top, 1));
  search_->position(w() - SearchBar::kWidth, top);
  redraw();
}

void TerminalWindow::resize(int x, int y, int w, int h) {
  const bool other = w != this->w() || h != this->h();
  N_Double_Window::resize(x, y, w, h);
  if (other && search_) lay_out();
}

void TerminalWindow::on_news(void *) {
  if (the_window) the_window->look_at_news();
}

void TerminalWindow::look_at_news() {
  bool other_tabs = false;
  for (std::size_t i = 0; i < sessions_.size(); ++i) {
    Session &session = *sessions_[i];
    if (!session.take_news()) continue;
    const bool chosen = static_cast<int>(i) == chosen_;
    if (chosen) screen_->news();
    bool bell = false;
    {
      const Session::Hold terminal = session.hold();
      bell = terminal->take_bell();
      if (terminal->title() != session.title) {
        session.title = terminal->title();
        other_tabs = true;
      }
    }
    if (!bell) continue;
    if (!chosen) other_tabs = session.wants_look = true;
    if (shown() && !Ntk::focus()) ask_for_attention(*this);
  }
  if (other_tabs) tabs_changed();
  for (std::size_t i = sessions_.size(); i-- > 0;)
    if (i < sessions_.size() && sessions_[i]->ended()) close_tab(static_cast<int>(i), false);
}

// --- what can be done

bool TerminalWindow::shortcut() {
  const int key = Ntk::event_key();
  const bool shift = Ntk::event_shift() != 0, control = Ntk::event_ctrl() != 0, alt = Ntk::event_alt() != 0;
  const int page = std::max(screen_->size().rows - 1, 1);
  if (key == NTK_F + 11 && !shift && !control && !alt) {
    toggle_fullscreen();
    return true;
  }
  if (shift && !control && !alt) {
    switch (key) {
      case NTK_Page_Up: screen_->scroll_by(page); return true;
      case NTK_Page_Down: screen_->scroll_by(-page); return true;
      case NTK_Home: screen_->scroll_to(Options::kMostHistory + 1); return true;
      case NTK_End: screen_->scroll_to(0); return true;
      case NTK_Insert: screen_->paste(false); return true;
      default: return false;
    }
  }
  if (alt && !control && !shift && key >= '1' && key <= '9' && sessions_.size() > 1) {
    if (key - '1' < static_cast<int>(sessions_.size())) show_tab(key - '1');
    return true;
  }
  if (!control || alt) return false;
  if (key == NTK_Tab || key == NTK_Page_Up || key == NTK_Page_Down) {
    if (sessions_.size() < 2) return key == NTK_Tab;
    show_tab(chosen_ + ((key == NTK_Tab && shift) || key == NTK_Page_Up ? -1 : 1));
    return true;
  }
  if (key == '+' || key == '=' || key == NTK_KP + '+') {
    zoom(options_.font_size + 1);
    return true;
  }
  if ((key == '-' && !shift) || key == NTK_KP + '-') {
    zoom(options_.font_size - 1);
    return true;
  }
  if ((key == '0' && !shift) || key == NTK_KP + '0') {
    zoom(0);
    return true;
  }
  if (!shift) return false;
  switch (key) {
    case 'c': screen_->copy(); return true;
    case 'v': screen_->paste(true); return true;
    case 'a': screen_->select_all(); return true;
    case 'f': find(); return true;
    case 't': add_tab({}, sessions_[static_cast<std::size_t>(chosen_)]->folder()); return true;
    case 'n': new_window(); return true;
    case 'w': close_tab(chosen_, true); return true;
    case 'q': close_window(); return true;
    default: return false;
  }
}

void TerminalWindow::show_menu(const std::string &link) {
  nde::Menu menu;
  if (!link.empty()) {
    menu.add(_("Open the Link"), [this, link] { open_link(link); });
    menu.add(_("Copy the Link"), [link] { Ntk::copy(link.c_str(), static_cast<int>(link.size()), 1); });
    menu.divider();
  }
  menu.add(_("Copy"), [this] { screen_->copy(); });
  if (!screen_->has_selection()) menu.disable_last();
  menu.add(_("Paste"), [this] { screen_->paste(true); });
  menu.add(_("Select All"), [this] { screen_->select_all(); });
  menu.add(_("Search..."), [this] { find(); });
  menu.divider();
  menu.add(_("New Tab"), [this] { add_tab({}, sessions_[static_cast<std::size_t>(chosen_)]->folder()); });
  menu.add(_("New Window"), [this] { new_window(); });
  menu.divider();
  menu.add(_("Larger Letters"), [this] { zoom(options_.font_size + 1); });
  menu.add(_("Smaller Letters"), [this] { zoom(options_.font_size - 1); });
  menu.add_check(_("Full Screen"), fullscreen_active() != 0, [this] { toggle_fullscreen(); });
  menu.divider();
  menu.add(_("Clear the History"), [this] {
    sessions_[static_cast<std::size_t>(chosen_)]->hold()->clear_history();
    screen_->news();
  });
  menu.add(_("Preferences..."), [this] {
    preferences_ = std::make_unique<Preferences>(options_, [this] {
      saved_ = options_;
      if (!saved_.save()) std::fputs("nexo-terminal: cannot write the configuration\n", stderr);
      options_changed();
    });
    preferences_->show();
  });
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);  // in the window that got the event
}

void TerminalWindow::open_link(const std::string &link) {
  if (const int error = nde::launch({"xdg-open", link}, {}); error != 0)
    n_alert("%s", _("The link can't be opened."));
}

void TerminalWindow::new_window() {
  // The program that is running, also when it isn't where programs are looked for.
  std::array<char, 4096> path{};
  const ssize_t length = readlink("/proc/self/exe", path.data(), path.size() - 1);
  const std::string own = length > 0 ? std::string(path.data(), static_cast<std::size_t>(length)) : "nexo-terminal";
  if (nde::launch({own}, sessions_[static_cast<std::size_t>(chosen_)]->folder()) != 0)
    n_alert("%s", _("Another terminal can't be opened."));
}

void TerminalWindow::zoom(int size) {
  options_.font_size = std::clamp(size ? size : saved_.font_size, Options::kSmallest, Options::kLargest);
  screen_->options_changed();
}

void TerminalWindow::toggle_fullscreen() {
  if (fullscreen_active()) fullscreen_off();
  else fullscreen();
}

void TerminalWindow::find() {
  search_->position(w() - SearchBar::kWidth, screen_->y());
  search_->open();
}

void TerminalWindow::end_find() {
  search_->hide();
  screen_->take_keyboard();
}

void TerminalWindow::options_changed() {
  const vt::Palette palette = palette_of(options_.colours, dark_desktop());
  for (const auto &session : sessions_) session->hold()->set_palette(palette);
  screen_->options_changed();
}

void TerminalWindow::use_desktop_look() {
  if (!settings_.available()) return;
  nde::use_look(settings_.text(nde::kTheme), settings_.text(nde::kAccent), settings_.text(nde::kCorners));
  if (!screen_) return;  // it is being made
  color(N_Relief::color(RELIEF_GROUND));
  search_->color(N_Relief::color(RELIEF_PLANE));
  options_changed();
  redraw();
}

int TerminalWindow::handle(int event) {
  if (event == NTK_SHORTCUT && shortcut()) return 1;
  // Escape would close the window; here it is a key like the others.
  if (event == NTK_SHORTCUT && Ntk::event_key() == NTK_Escape) return 1;
  return N_Double_Window::handle(event);
}

}  // namespace nexo
