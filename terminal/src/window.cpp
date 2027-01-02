// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window.hpp"

#include <NTK/N_Menu_Bar.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>
#include <X11/Xutil.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <utility>

#include "colours.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "look.hpp"
#include "icons.hpp"
#include "menus.hpp"
#include "picture_file.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kTabs = 40, kMenuBar = 32;
constexpr int kNameWidth = 260;  // of a file in the menu, in pixels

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

const ActionInfo &info_of(Action action) { return *std::ranges::find(actions(), action, &ActionInfo::action); }

// Its menus are made when they are opened, as they show how things are then.
class MenuBar : public N_Menu_Bar {
 public:
  using Fill = std::function<void(nde::Menu &)>;
  MenuBar(int x, int y, int w, int h, Fill fill) : N_Menu_Bar(x, y, w, h), fill_(std::move(fill)) {
    box(NTK_FLAT_BOX);
    clear_visible_focus();
    refill();
    callback([](N_Widget *, void *self) {
      const auto *bar = static_cast<MenuBar *>(self);
      bar->shown_->run(bar->mvalue());
    }, this);
  }
  int handle(int event) override {
    if (event == NTK_SHORTCUT) return 0;  // keys are for the terminal, F10 too
    if (event == NTK_PUSH) refill();
    return N_Menu_Bar::handle(event);
  }

 private:
  void refill() {
    auto next = std::make_unique<nde::Menu>();
    fill_(*next);
    menu(next->items());
    shown_ = std::move(next);  // the old one only now, as the bar pointed to it
  }

  Fill fill_;
  std::unique_ptr<nde::Menu> shown_;
};

}  // namespace

TerminalWindow::TerminalWindow(Start start)
    : N_Double_Window(800, 520), start_(std::move(start)), settings_([this] { use_desktop_look(); }) {
  options_.load();
  saved_ = options_;
  xclass("nexo-terminal");
  copy_label(start_.title.empty() ? _("Terminal") : start_.title.c_str());
  color(N_Relief::color(RELIEF_GROUND));
  border(options_.border);
  menu_bar_ = new MenuBar(0, 0, w(), kMenuBar, [this](nde::Menu &menu) { fill_menu_bar(menu); });
  tabs_ = new nde::Tabs(0, 0, w(), kTabs,
                   {.choose = [this](int tab) { show_tab(tab); },
                    .close = [this](int tab) { close_tab(tab, true); },
                    .move = [this](int from, int to) { move_tab(from, to); },
                    .add = [this] { act(Action::NewTab); },
                    .middle_closes = [this] { return options_.middle_closes_tabs; }});
  view_ = new SplitView(0, 0, w(), h(), options_,
                        {.shortcut = [this] { return shortcut(); },
                         .menu = [this](const std::string &link) { show_menu(link); },
                         .open = [this](const std::string &link) { open_link(link); },
                         .may_paste = [this](const std::string &text) { return may_paste(text); },
                         .chosen = [this] { tabs_changed(); }});
  search_ = new SearchBar(w() - SearchBar::kWidth, 0,
                          {.find = [this](const std::string &text, bool back, bool anew) { return screen().find(text, back, anew); },
                           .closed = [this] { end_find(); }});
  end();
  int width = 0, height = 0;
  screen().natural_size(options_.columns, options_.rows, width, height);
  resizable(view_);
  size(width, height + (options_.menu_bar ? kMenuBar : 0) + (options_.always_tabs ? kTabs : 0));
  size_range(240, 120);
  callback([](N_Widget *, void *self) { static_cast<TerminalWindow *>(self)->close_window(); }, this);
  use_ground();
  the_window = this;
  lay_out();
  add_tab(start_.command, start_.folder.empty() ? options_.folder : start_.folder);
}

TerminalWindow::~TerminalWindow() {
  the_window = nullptr;
  view_->show_page(nullptr);
}

void TerminalWindow::show() {
  const bool first = !shown();
  N_Double_Window::show();
  if (first && options_.maximised) maximize();
}

// --- tabs

std::unique_ptr<Session> TerminalWindow::new_session(const std::vector<std::string> &command, const std::string &folder) {
  Child::Command run{.words = command};
  if (run.words.empty()) {
    if (options_.command.empty()) run = {.words = {shell()}, .login = options_.login_shell};
    else run.words = {"/bin/sh", "-c", options_.command};
  }
  try {
    return std::make_unique<Session>(run, folder, screen().size(), options_, palette_of(options_, dark_desktop()),
                                     [] { Ntk::awake(on_news, nullptr); });
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-terminal: %s\n", error.what());
    if (pages_.empty()) throw;
    n_alert("%s", _("Another terminal can't be opened."));
    return nullptr;
  }
}

void TerminalWindow::add_tab(const std::vector<std::string> &command, const std::string &folder) {
  std::unique_ptr<Session> session = new_session(command, folder);
  if (!session) return;
  auto added = std::make_unique<TabPage>(next_terminal_);
  added->sessions.emplace(next_terminal_++, std::move(session));
  const int at = options_.tab_beside && !pages_.empty() ? chosen_ + 1 : static_cast<int>(pages_.size());
  pages_.insert(pages_.begin() + at, std::move(added));
  lay_out();
  show_tab(at);
}

void TerminalWindow::show_tab(int tab) {
  const int count = static_cast<int>(pages_.size());
  if (count == 0) return;
  search_->hide();  // it searched in another terminal
  chosen_ = (tab % count + count) % count;
  for (const auto &[id, session] : page().sessions) session->wants_look = false;
  view_->show_page(&page());
  screen().take_keyboard();
  tabs_changed();
}

void TerminalWindow::move_tab(int from, int to) {
  const int count = static_cast<int>(pages_.size());
  if (from < 0 || to < 0 || from >= count || to >= count) return;
  std::swap(pages_[static_cast<std::size_t>(from)], pages_[static_cast<std::size_t>(to)]);
  if (chosen_ == from) chosen_ = to;
  else if (chosen_ == to) chosen_ = from;
  tabs_changed();
}

void TerminalWindow::close_tab(int tab, bool ask) {
  const auto at = static_cast<std::size_t>(tab);
  if (tab < 0 || at >= pages_.size()) return;
  const TabPage *const closing = pages_[at].get();
  if (ask && std::ranges::any_of(closing->sessions, [](const auto &one) { return one.second->busy(); }) &&
      n_choice("%s", _("Cancel"), _("Close"), nullptr, _("A program is still running in this terminal. Close it?")) != 1)
    return;
  // It may have ended, or have another place, meanwhile.
  const auto found = std::ranges::find(pages_, closing, &std::unique_ptr<TabPage>::get);
  if (found == pages_.end()) return;
  if (pages_.size() == 1) {
    hide();
    return;
  }
  constexpr std::size_t kMostClosed = 20;
  closed_.push_back(closing->session().folder());
  if (closed_.size() > kMostClosed) closed_.erase(closed_.begin());
  const int now = static_cast<int>(found - pages_.begin());
  if (now == chosen_) view_->show_page(nullptr);
  pages_.erase(found);
  if (chosen_ > now || chosen_ == static_cast<int>(pages_.size())) --chosen_;
  lay_out();
  show_tab(chosen_);
}

void TerminalWindow::close_others() {
  const TabPage *const stays = &page();
  for (int tab = static_cast<int>(pages_.size()) - 1; tab >= 0; --tab)
    if (tab < static_cast<int>(pages_.size()) && pages_[static_cast<std::size_t>(tab)].get() != stays) close_tab(tab, true);
}

// --- terminals beside each other

void TerminalWindow::split(bool below) {
  std::unique_ptr<Session> session = new_session({}, page().session().folder());
  if (!session) return;
  const int added = next_terminal_++;
  page().sessions.emplace(added, std::move(session));
  page().splits.split(page().chosen, added, below);
  choose_terminal(added);
}

void TerminalWindow::choose_terminal(int terminal) {
  page().chosen = terminal;
  page().maximised = false;
  show_tab(chosen_);
}

void TerminalWindow::close_terminal(int tab, int terminal, bool ask) {
  TabPage &from = *pages_.at(static_cast<std::size_t>(tab));
  if (from.sessions.size() < 2) return close_tab(tab, ask);
  if (ask && from.sessions.at(terminal)->busy() &&
      n_choice("%s", _("Cancel"), _("Close"), nullptr, _("A program is still running in this terminal. Close it?")) != 1)
    return;
  const auto still = std::ranges::find(pages_, &from, &std::unique_ptr<TabPage>::get);
  if (still == pages_.end() || !from.sessions.contains(terminal)) return;  // it ended meanwhile
  const bool shown = &from == &page();
  if (from.sessions.size() < 2) return close_tab(static_cast<int>(still - pages_.begin()), false);
  if (from.chosen == terminal) {
    // The keyboard goes to the one that is nearest.
    int next = -1;
    for (const Way way : {Way::Left, Way::Up, Way::Right, Way::Down})
      if (next < 0) next = from.splits.neighbour(terminal, way, view_->area());
    from.chosen = next;
    from.maximised = false;
  }
  if (shown) view_->show_page(nullptr);
  from.splits.remove(terminal);
  from.sessions.erase(terminal);
  if (from.chosen < 0) from.chosen = from.sessions.begin()->first;
  if (shown) show_tab(chosen_);
}

void TerminalWindow::close_window() {
  const bool busy = std::ranges::any_of(pages_, [](const auto &page) {
    return std::ranges::any_of(page->sessions, [](const auto &one) { return one.second->busy(); });
  });
  if (busy && n_choice("%s", _("Cancel"), _("Close"), nullptr,
                       _("Programs are still running in this window. Close it?")) != 1)
    return;
  hide();
}

std::string TerminalWindow::title_of(const TabPage &page) const {
  const std::string &own = options_.title, &program = page.session().title;
  const std::string usual = own.empty() ? _("Terminal") : own;
  if (options_.title_from == TitleFrom::Own || program.empty()) return usual;
  if (options_.title_from == TitleFrom::Program || own.empty()) return program;
  return options_.title_from == TitleFrom::OwnFirst ? own + " - " + program : program + " - " + own;
}

void TerminalWindow::tabs_changed() {
  std::vector<nde::Tabs::Tab> tabs;
  for (const auto &page : pages_) {
    const bool wants = std::ranges::any_of(page->sessions, [](const auto &one) { return one.second->wants_look; });
    tabs.push_back({.title = title_of(*page), .wants_look = wants});
  }
  const std::string &title = start_.title.empty() ? tabs[static_cast<std::size_t>(chosen_)].title : start_.title;
  if (title != shown_title_) {
    shown_title_ = title;
    copy_label(title.c_str());
  }
  if (tabs_->visible()) tabs_->show_tabs(std::move(tabs), chosen_);
}

void TerminalWindow::lay_out() {
  const auto place = [this](N_Widget *bar, bool wanted, int top, int height) {
    if (wanted) bar->show();
    else bar->hide();
    bar->resize(0, top, w(), height);
    return wanted ? top + height : top;
  };
  int top = place(menu_bar_, options_.menu_bar && !fullscreen_active(), 0, kMenuBar);
  top = place(tabs_, pages_.size() > 1 || options_.always_tabs, top, kTabs);
  view_->resize(0, top, w(), std::max(h() - top, 1));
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

bool TerminalWindow::look_at_news(TabPage &page, int terminal, Session &session) {
  const bool seen = &page == &this->page();
  Screen *const screen = seen ? view_->screen_of(session) : nullptr;
  if (screen) screen->news();
  bool bell = false, other = false;
  std::optional<vt::Terminal::Copied> copied;
  {
    const Session::Hold hold = session.hold();
    bell = hold->take_bell();
    copied = hold->take_copied();
    if (hold->title() != session.title) {
      session.title = hold->title();
      other = page.chosen == terminal;
    }
  }
  if (copied) Ntk::copy(copied->text.c_str(), static_cast<int>(copied->text.size()), copied->primary ? 0 : 1);
  if (!bell) return other;
  if (options_.bell_sounds) n_beep();
  if (options_.bell_flashes && screen) screen->flash();
  if (!seen) other = session.wants_look = true;
  if (shown() && !Ntk::focus()) ask_for_attention(*this);
  return other;
}

void TerminalWindow::look_at_news() {
  bool other_tabs = false;
  std::vector<int> ended;
  for (const auto &page : pages_) {
    for (const auto &[id, session] : page->sessions) {
      if (session->take_news()) other_tabs |= look_at_news(*page, id, *session);
      if (session->ended()) ended.push_back(id);
    }
  }
  if (other_tabs) tabs_changed();
  for (const int id : ended) {
    const auto page = std::ranges::find_if(pages_, [id](const auto &one) { return one->sessions.contains(id); });
    if (page != pages_.end()) close_terminal(static_cast<int>(page - pages_.begin()), id, false);
  }
}

// --- what can be done

bool TerminalWindow::shortcut() {
  const auto action = action_for(options_.shortcuts, {.key = Ntk::event_key(), .control = Ntk::event_ctrl() != 0,
                                                      .shift = Ntk::event_shift() != 0, .alt = Ntk::event_alt() != 0});
  return action && act(*action);
}

bool TerminalWindow::act_on_tabs(Action action) {
  const int count = static_cast<int>(pages_.size());
  if (action >= Action::Tab1 && action <= Action::Tab9) {
    const int tab = static_cast<int>(action) - static_cast<int>(Action::Tab1);
    if (count < 2) return false;
    if (tab < count) show_tab(tab);
    return true;
  }
  switch (action) {
    case Action::NewTab: add_tab({}, page().session().folder()); return true;
    case Action::NewWindow: new_window(); return true;
    case Action::ReopenTab: {
      if (closed_.empty()) return false;
      const std::string folder = std::move(closed_.back());
      closed_.pop_back();
      add_tab({}, folder);
      return true;
    }
    case Action::CloseTerminal: close_terminal(chosen_, page().chosen, true); return true;
    case Action::CloseTab: close_tab(chosen_, true); return true;
    case Action::CloseOthers: close_others(); return true;
    case Action::CloseWindow: close_window(); return true;
    case Action::NextTab:
    case Action::PreviousTab:
      if (count < 2) return false;
      show_tab(chosen_ + (action == Action::NextTab ? 1 : -1));
      return true;
    case Action::MoveTabRight:
    case Action::MoveTabLeft:
      if (count < 2) return false;
      move_tab(chosen_, chosen_ + (action == Action::MoveTabRight ? 1 : -1));
      return true;
    default: return false;
  }
}

bool TerminalWindow::act_on_splits(Action action) {
  const auto go = [this](Way way) {
    if (page().maximised) return false;
    const int next = page().splits.neighbour(page().chosen, way, view_->area());
    if (next < 0) return false;
    choose_terminal(next);
    return true;
  };
  const auto grow = [this](Way way) {
    constexpr int kStep = 24;
    if (page().sessions.size() < 2 || page().maximised) return false;
    page().splits.grow(page().chosen, way, kStep, view_->area());
    view_->show_page(&page());
    return true;
  };
  switch (action) {
    case Action::SplitRight: split(false); return true;
    case Action::SplitDown: split(true); return true;
    case Action::GoLeft: return go(Way::Left);
    case Action::GoRight: return go(Way::Right);
    case Action::GoUp: return go(Way::Up);
    case Action::GoDown: return go(Way::Down);
    case Action::GrowLeft: return grow(Way::Left);
    case Action::GrowRight: return grow(Way::Right);
    case Action::GrowUp: return grow(Way::Up);
    case Action::GrowDown: return grow(Way::Down);
    case Action::NextTerminal: {
      const std::vector<Splits::Part> parts = page().splits.parts(view_->area());
      if (parts.size() < 2) return false;
      const auto at = std::ranges::find(parts, page().chosen, &Splits::Part::terminal);
      choose_terminal(at + 1 >= parts.end() ? parts.front().terminal : (at + 1)->terminal);
      return true;
    }
    case Action::Maximise:
      if (page().sessions.size() < 2) return false;
      page().maximised = !page().maximised;
      show_tab(chosen_);
      return true;
    default: return false;
  }
}

bool TerminalWindow::act_on_text(Action action) {
  const int one_page = std::max(screen().size().rows - 1, 1);
  switch (action) {
    case Action::Copy: screen().copy(); return true;
    case Action::Paste: screen().paste(true); return true;
    case Action::PasteSelection: screen().paste(false); return true;
    case Action::SelectAll: screen().select_all(); return true;
    case Action::Find: find(); return true;
    case Action::FindNext:
    case Action::FindPrevious: search_->look(action == Action::FindPrevious); return true;
    case Action::ClearHistory: page().session().hold()->clear_history(); screen().news(); return true;
    case Action::Reset: page().session().hold()->start_again(); screen().news(); return true;
    case Action::PageUp: screen().scroll_by(one_page); return true;
    case Action::PageDown: screen().scroll_by(-one_page); return true;
    case Action::LineUp: screen().scroll_by(1); return true;
    case Action::LineDown: screen().scroll_by(-1); return true;
    case Action::Top: screen().scroll_to(Options::kMostHistory + 1); return true;
    case Action::Bottom: screen().scroll_to(0); return true;
    default: return false;
  }
}

bool TerminalWindow::act(Action action) {
  switch (action) {
    case Action::Larger: zoom(options_.font_size + 1); return true;
    case Action::Smaller: zoom(options_.font_size - 1); return true;
    case Action::UsualSize: zoom(0); return true;
    case Action::FullScreen: toggle_fullscreen(); return true;
    case Action::MenuBar: toggle_menu_bar(); return true;
    case Action::OpenFolder: open_folder(); return true;
    case Action::Preferences: show_preferences(); return true;
    default: return act_on_tabs(action) || act_on_splits(action) || act_on_text(action);
  }
}

namespace {

const char *symbol_of(Action action) {
  switch (action) {
    case Action::Copy: return "edit-copy-symbolic";
    case Action::Paste: return "edit-paste-symbolic";
    case Action::SelectAll: return "edit-select-all-symbolic";
    case Action::Find: return "edit-find-symbolic";
    case Action::NewTab: return "tab-new-symbolic";
    case Action::NewWindow: return "window-new-symbolic";
    case Action::SplitRight: return "view-dual-symbolic";
    case Action::SplitDown: return "view-list-symbolic";
    case Action::CloseTerminal:
    case Action::CloseTab:
    case Action::CloseWindow: return "window-close-symbolic";
    case Action::OpenFolder: return "folder-open-symbolic";
    case Action::Larger: return "zoom-in-symbolic";
    case Action::Smaller: return "zoom-out-symbolic";
    case Action::UsualSize: return "zoom-original-symbolic";
    case Action::ClearHistory: return "edit-clear-all-symbolic";
    case Action::Reset: return "view-refresh-symbolic";
    case Action::Preferences: return "preferences-system-symbolic";
    default: return nullptr;  // the rest stays quiet
  }
}

}  // namespace

void TerminalWindow::add_action(nde::Menu &menu, Action action) {
  const char *const symbol = symbol_of(action);
  menu.add(_(info_of(action).title), [this, action] { act(action); }, symbol ? nde::first_icon({symbol}, nde::kMenuIcon) : nullptr);
  const std::vector<Shortcut> &keys = options_.shortcuts[static_cast<std::size_t>(action)];
  if (keys.empty()) return;
  const Shortcut &key = keys.front();
  menu.show_key(key.key | (key.control ? NTK_CTRL : 0) | (key.shift ? NTK_SHIFT : 0) | (key.alt ? NTK_ALT : 0));
}

void TerminalWindow::add_check(nde::Menu &menu, Action action, bool on) {
  add_action(menu, action);
  menu.check_last(on);
}

void TerminalWindow::fill_menu_bar(nde::Menu &menu) {
  const bool made = !pages_.empty(), several = pages_.size() > 1, parts = made && page().sessions.size() > 1;
  const auto add = [&](std::initializer_list<Action> list) { for (const Action action : list) add_action(menu, action); };
  const auto add_if = [&](bool possible, Action action) {
    add_action(menu, action);
    if (!possible) menu.disable_last();
  };
  menu.begin(_("File"), nullptr);
  add({Action::NewTab, Action::NewWindow});
  menu.divider();
  add({Action::SplitRight, Action::SplitDown});
  menu.divider();
  add({Action::OpenFolder});
  menu.divider();
  add_if(!closed_.empty(), Action::ReopenTab);
  add({Action::CloseTerminal, Action::CloseTab, Action::CloseWindow});
  menu.end();
  menu.begin(_("Edit"), nullptr);
  add_if(made && screen().has_selection(), Action::Copy);
  add({Action::Paste, Action::PasteSelection, Action::SelectAll});
  menu.divider();
  add({Action::Preferences});
  menu.end();
  menu.begin(_("View"), nullptr);
  add_check(menu, Action::MenuBar, options_.menu_bar);
  add_check(menu, Action::FullScreen, fullscreen_active() != 0);
  menu.divider();
  add({Action::Larger, Action::Smaller, Action::UsualSize});
  menu.end();
  menu.begin(_("Terminal"), nullptr);
  add({Action::Find, Action::FindNext, Action::FindPrevious});
  menu.divider();
  add_if(parts, Action::NextTerminal);
  add_check(menu, Action::Maximise, made && page().maximised);
  if (!parts) menu.disable_last();
  menu.divider();
  add({Action::Reset, Action::ClearHistory});
  menu.end();
  menu.begin(_("Tabs"), nullptr);
  for (const Action action : {Action::PreviousTab, Action::NextTab, Action::MoveTabLeft, Action::MoveTabRight,
                              Action::CloseOthers})
    add_if(several, action);
  menu.end();
}

void TerminalWindow::show_menu(const std::string &link) {
  nde::Menu menu;
  if (!link.empty()) {
    const bool is_file = link.front() == '/';
    const auto copy = [link] { Ntk::copy(link.c_str(), static_cast<int>(link.size()), 1); };
    if (is_file) {
      const std::filesystem::path file = link;
      // TRANSLATORS: %s is the name of a file
      menu.add(nde::format(_("Open %s"), nde::shortened(nde::printable(file.filename().string()), kNameWidth)), "document-open-symbolic", [this, link] { open_link(link); });
      menu.add(_("Open the Folder with It"), "folder-open-symbolic", [this, folder = file.parent_path().string()] { open_link(folder); });
      menu.add(_("Copy the Path"), "edit-copy-symbolic", copy);
    } else {
      menu.add(_("Open the Link"), "web-browser-symbolic", [this, link] { open_link(link); });
      menu.add(_("Copy the Link"), "edit-copy-symbolic", copy);
    }
    menu.divider();
  }
  add_action(menu, Action::Copy);
  if (!screen().has_selection()) menu.disable_last();
  for (const Action action : {Action::Paste, Action::SelectAll, Action::Find}) add_action(menu, action);
  menu.divider();
  for (const Action action : {Action::NewTab, Action::NewWindow}) add_action(menu, action);
  menu.divider();
  for (const Action action : {Action::SplitRight, Action::SplitDown}) add_action(menu, action);
  if (page().sessions.size() > 1) add_check(menu, Action::Maximise, page().maximised);
  add_action(menu, Action::CloseTerminal);
  menu.divider();
  add_check(menu, Action::MenuBar, options_.menu_bar);
  add_check(menu, Action::FullScreen, fullscreen_active() != 0);
  add_action(menu, Action::Preferences);
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);  // in the window that got the event
}

bool TerminalWindow::may_paste(const std::string &text) const {
  const auto ends = static_cast<unsigned long>(std::ranges::count(text, '\n'));
  const unsigned long lines = ends + (text.ends_with('\n') ? 0 : 1);
  std::array<char, 512> question{};
  std::snprintf(question.data(), question.size(),
                ngettext("Paste %lu line? The program here may run it as a command at once.",
                         "Paste %lu lines? The program here may run each of them as a command at once.", lines),
                lines);
  return n_choice("%s", _("Cancel"), _("Paste"), nullptr, question.data()) == 1;
}

void TerminalWindow::open_link(const std::string &link) {
  if (const int error = nde::launch({"xdg-open", link}, {}); error != 0)
    n_alert("%s", link.front() == '/' ? _("The file can't be opened.") : _("The link can't be opened."));
}

void TerminalWindow::open_folder() {
  const std::string folder = page().session().folder();
  if (folder.empty() || nde::launch({"xdg-open", folder}, {}) != 0) n_alert("%s", _("The folder can't be opened."));
}

void TerminalWindow::new_window() {
  // The program that is running, also when it isn't where programs are looked for.
  std::array<char, 4096> path{};
  const ssize_t length = readlink("/proc/self/exe", path.data(), path.size() - 1);
  const std::string own = length > 0 ? std::string(path.data(), static_cast<std::size_t>(length)) : "nexo-terminal";
  if (nde::launch({own, "--working-directory=" + page().session().folder()}, {}) != 0)
    n_alert("%s", _("Another terminal can't be opened."));
}

void TerminalWindow::zoom(int size) {
  options_.font_size = std::clamp(size ? size : saved_.font_size, Options::kSmallest, Options::kLargest);
  view_->options_changed();
}

void TerminalWindow::toggle_menu_bar() {
  options_.menu_bar = !options_.menu_bar;
  const int size = std::exchange(options_.font_size, saved_.font_size);
  save_options();
  options_.font_size = size;
  lay_out();
}

void TerminalWindow::toggle_fullscreen() {
  if (fullscreen_active()) fullscreen_off();
  else fullscreen();
  lay_out();
}

void TerminalWindow::show_preferences() {
  options_.font_size = saved_.font_size;  // what is chosen there is for ever
  preferences_ = std::make_unique<Preferences>(options_, [this] {
    save_options();
    options_changed();
  });
  preferences_->show();
}

void TerminalWindow::find() {
  search_->position(w() - SearchBar::kWidth, view_->y());
  search_->open();
}

void TerminalWindow::end_find() {
  search_->hide();
  screen().take_keyboard();
}

void TerminalWindow::save_options() {
  saved_ = options_;
  if (!saved_.save()) std::fputs("nexo-terminal: cannot write the configuration\n", stderr);
}

void TerminalWindow::options_changed() {
  const vt::Palette palette = palette_of(options_, dark_desktop());
  for (const auto &page : pages_) {
    for (const auto &[id, session] : page->sessions) {
      const Session::Hold hold = session->hold();
      hold->set_palette(palette);
      hold->set_habits(options_.habits);
    }
  }
  if ((border() != 0) != options_.border) border(options_.border);
  use_ground();
  view_->options_changed();
  lay_out();
  if (!pages_.empty()) tabs_changed();
}

void TerminalWindow::use_ground() {
  constexpr double kPercent = 100;
  const bool see_through = options_.ground == Ground::SeeThrough && screen().has_gl();
  const double opacity = see_through ? std::min(options_.opacity / kPercent, 0.99) : 1;
  // Only OpenGL's part is see-through; the bars are for reading.
  if (background_opacity() != opacity) background_opacity(opacity);
  const std::string wanted = options_.ground == Ground::Picture ? options_.picture : std::string();
  if (wanted == picture_) return;
  picture_ = wanted;
  view_->set_behind(read_picture(wanted));
}

void TerminalWindow::use_desktop_look() {
  if (!settings_.available()) return;
  nde::use_look(settings_.look());
  if (!search_) return;  // it is being made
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
