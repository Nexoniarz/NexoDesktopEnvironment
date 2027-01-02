// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "program_editor.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Flex.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Return_Button.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Search_Input.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/N_Switch.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "ask_for_files.hpp"
#include "fit.hpp"
#include "form.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "program_entry.hpp"
#include "quit_signals.hpp"
#include "text.hpp"

namespace nde {

namespace {

struct Picture {
  std::string icon, name;
};

// Those in common/logos/programs.
std::vector<Picture> own_pictures() {
  return {
      {"nexo-program-games", _("Game")},          {"nexo-program-music", _("Music")},
      {"nexo-program-video", _("Film")},          {"nexo-program-camera", _("Camera")},
      {"nexo-program-headphones", _("Headphones")}, {"nexo-program-paint", _("Painting")},
      {"nexo-program-internet", _("Internet")},   {"nexo-program-mail", _("Letter")},
      {"nexo-program-chat", _("Talk")},           {"nexo-program-cloud", _("Cloud")},
      {"nexo-program-download", _("Download")},   {"nexo-program-documents", _("Document")},
      {"nexo-program-books", _("Book")},          {"nexo-program-school", _("School")},
      {"nexo-program-science", _("Science")},     {"nexo-program-chart", _("Chart")},
      {"nexo-program-money", _("Money")},         {"nexo-program-calendar", _("Calendar")},
      {"nexo-program-clock", _("Clock")},         {"nexo-program-map", _("Map")},
      {"nexo-program-code", _("Source code")},    {"nexo-program-terminal", _("Terminal")},
      {"nexo-program-tools", _("Tool")},          {"nexo-program-settings", _("Settings")},
      {"nexo-program-lock", _("Padlock")},           {"nexo-program-home", _("House")},
      {"nexo-program-heart", _("Heart")},         {"nexo-program-star", _("Star")},
      {"nexo-program-bolt", _("Lightning")},      {"nexo-program-rocket", _("Rocket")},
  };
}

// Of all installed programs, by their names, each picture once.
std::vector<Picture> pictures_of(const Apps &apps) {
  std::vector<Picture> out;
  for (const auto &[id, app] : apps.all())
    if (app.listed && !app.icon.empty()) out.push_back({app.icon, printable(app.name)});
  std::ranges::stable_sort(out, [](const Picture &a, const Picture &b) { return std::strcoll(a.name.c_str(), b.name.c_str()) < 0; });
  std::set<std::string> seen;
  std::erase_if(out, [&seen](const Picture &p) { return !seen.insert(p.icon).second; });
  return out;
}

// Pictures in rows, below headings. One is chosen, with the mouse or the arrow keys.
class PictureGrid : public N_Widget {
 public:
  struct Part {
    std::string heading;
    std::vector<Picture> pictures;
  };
  PictureGrid(std::function<void()> changed, std::function<void()> taken)
      : N_Widget(0, 0, 0, 0), changed_(std::move(changed)), taken_(std::move(taken)) {}

  void show_parts(std::vector<Part> parts) {
    parts_ = std::move(parts);
    std::erase_if(parts_, [](const Part &part) { return part.pictures.empty(); });
    place(w());
    size_changed();
    redraw();
  }
  void choose(const std::string &icon) {
    chosen_ = icon;
    redraw();
  }
  const std::string &chosen() const { return chosen_; }
  bool empty() const { return cells_.empty(); }

  void natural_size(int &width, int &height) override {
    width = kColumns * kCell;
    height = place(width);
  }
  int height_for(int width) override { return place(width); }
  int least_width() override { return kCell; }
  void resize(int x, int y, int width, int height) override {
    N_Widget::resize(x, y, width, height);
    place(width);
  }

  int handle(int event) override {
    switch (event) {
      case NTK_PUSH:
        take_focus();
        if (const Cell *cell = cell_at(Ntk::event_x() - x(), Ntk::event_y() - y())) {
          const bool again = Ntk::event_clicks() > 0 && cell->picture->icon == chosen_;
          take(*cell);
          if (again) taken_();
        }
        return 1;
      case NTK_FOCUS:
      case NTK_UNFOCUS: redraw(); return 1;
      case NTK_KEYBOARD: return step(Ntk::event_key()) ? 1 : 0;
      case NTK_ENTER:
      case NTK_MOVE: {
        const Cell *cell = cell_at(Ntk::event_x() - x(), Ntk::event_y() - y());
        copy_tooltip(cell ? cell->picture->name.c_str() : nullptr);
        return 1;
      }
      default: return N_Widget::handle(event);
    }
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    for (std::size_t i = 0; i < parts_.size(); ++i) {
      n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
      n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
      n_draw(parts_[i].heading.c_str(), x() + kInset, y() + headings_[i], w() - 2 * kInset, kHeading, NTK_ALIGN_LEFT | NTK_ALIGN_CLIP, nullptr, 0);
    }
    for (const Cell &cell : cells_) {
      const int left = x() + cell.x, top = y() + cell.y;
      if (!n_not_clipped(left, top, kCell, kCell)) continue;  // most are out of sight, and not read yet
      if (cell.picture->icon == chosen_) {
        const double round = N_Relief::radius(RELIEF_RADIUS_KEY);
        N_Theme::fill_rounded(left + 2, top + 2, kCell - 4, kCell - 4, round, N_Relief::rgb(RELIEF_CHOSEN));
        if (Ntk::focus() == this && N_Relief::focus_visible())
          N_Theme::line_rounded(left + 2, top + 2, kCell - 4, kCell - 4, round, N_Relief::rgb(RELIEF_ACCENT), 2);
      }
      N_Image *icon = find_icon(cell.picture->icon, kIcon);
      if (!icon) icon = generic_icon(kIcon);
      if (icon) icon->draw(left + (kCell - icon->w()) / 2, top + (kCell - icon->h()) / 2);
    }
  }

 private:
  static constexpr int kColumns = 8, kCell = 64, kIcon = 40, kHeading = 30, kInset = 8;
  struct Cell {
    int x, y;
    const Picture *picture;
  };

  // Where everything is at this width; returns the height.
  int place(int width) {
    cells_.clear();
    headings_.clear();
    const int columns = std::max(width / kCell, 1);
    int top = 0;
    for (const Part &part : parts_) {
      headings_.push_back(top);
      top += kHeading;
      int at = 0;
      for (const Picture &picture : part.pictures) {
        if (at == columns) {
          at = 0;
          top += kCell;
        }
        cells_.push_back({at++ * kCell, top, &picture});
      }
      top += kCell + kInset;
    }
    return std::max(top, 1);
  }
  const Cell *cell_at(int px, int py) const {
    const auto it = std::ranges::find_if(cells_, [&](const Cell &c) { return px >= c.x && px < c.x + kCell && py >= c.y && py < c.y + kCell; });
    return it == cells_.end() ? nullptr : &*it;
  }
  void take(const Cell &cell) {
    chosen_ = cell.picture->icon;
    auto *scroll = dynamic_cast<N_Scroll *>(parent());
    if (scroll) {
      const int above = scroll->y() - (y() + cell.y), below = y() + cell.y + kCell - scroll->y() - scroll->h();
      if (above > 0) scroll->scroll_to(0, scroll->yposition() - above);
      else if (below > 0) scroll->scroll_to(0, scroll->yposition() + below);
    }
    redraw();
    changed_();
  }
  bool step(int key) {
    if (cells_.empty() || (key != NTK_Left && key != NTK_Right && key != NTK_Up && key != NTK_Down)) return false;
    const auto now = std::ranges::find_if(cells_, [this](const Cell &c) { return c.picture->icon == chosen_; });
    if (now == cells_.end()) {
      take(cells_.front());
      return true;
    }
    if (key == NTK_Left || key == NTK_Right) {
      const auto next = key == NTK_Left ? (now == cells_.begin() ? now : now - 1) : (now + 1 == cells_.end() ? now : now + 1);
      take(*next);
      return true;
    }
    // The nearest row above or below, and in it what is the nearest to this column.
    const Cell *best = nullptr;
    for (const Cell &cell : cells_) {
      const int down = key == NTK_Down ? cell.y - now->y : now->y - cell.y;
      if (down <= 0) continue;
      const int best_down = best ? std::abs(best->y - now->y) : 0;
      if (!best || down < best_down || (down == best_down && std::abs(cell.x - now->x) < std::abs(best->x - now->x))) best = &cell;
    }
    if (best) take(*best);
    return true;
  }

  std::function<void()> changed_, taken_;
  std::vector<Part> parts_;
  std::vector<Cell> cells_;    // point into parts_
  std::vector<int> headings_;  // where each part begins
  std::string chosen_;
};

class IconChooser : public N_Double_Window {
 public:
  IconChooser(const Apps &apps, const std::string &now, const std::string &first, const char *program)
      : N_Double_Window(kWidth, kHeight), own_(own_pictures()), others_(pictures_of(apps)) {
    copy_label(_("Choose a picture"));
    xclass(program);
    set_modal();
    callback([](N_Widget *window, void *) { window->hide(); });
    auto *page = new N_Column(kGap);
    page->margin(kEdge);
    search_ = new N_Search_Input(0, 0, 0, 0);
    search_->placeholder(_("Search pictures"));
    search_->when(NTK_WHEN_CHANGED);
    search_->on([this] { fill(); });
    scroll_ = new N_Scroll(0, 0, 0, 0);
    scroll_->type(N_Scroll::VERTICAL);
    grid_ = new PictureGrid([this] { yes_->activate(); }, [this] { accept(grid_->chosen()); });
    scroll_->end();
    scroll_->content(grid_);
    page->grow(scroll_);
    auto *keys = new N_Row;
    auto *file = new N_Button(0, 0, 0, 0, _("A file…"));
    file->on([this] { ask_file(); });
    if (!first.empty() && first != now) {
      auto *back = new N_Button(0, 0, 0, 0, _("The program's own"));
      back->on([this, first] { accept(first); });
    }
    keys->space();
    auto *no = new N_Button(0, 0, 0, 0, _("Cancel"));
    no->on([this] { hide(); });
    yes_ = new N_Return_Button(0, 0, 0, 0, _("Use it"));
    yes_->on([this] { accept(grid_->chosen()); });
    yes_->deactivate();
    keys->end();
    page->end();
    end();
    content(page);
    resizable(page);
    fit_to_screen(*this);
    grid_->choose(now);
    fill();
  }

  std::optional<std::string> run() {
    show();
    search_->take_focus();
    run_dialog(*this);
    return chosen_;
  }

 private:
  static constexpr int kWidth = 580, kHeight = 560, kEdge = 20, kGap = 12;

  void fill() {
    const std::string wanted = plain(search_->value());
    const auto found = [&wanted](const std::vector<Picture> &from) {
      std::vector<Picture> out;
      std::ranges::copy_if(from, std::back_inserter(out), [&wanted](const Picture &p) { return plain(p.name).find(wanted) != std::string::npos; });
      return out;
    };
    grid_->show_parts({{_("Built in"), found(own_)}, {_("Of other programs"), found(others_)}});
    scroll_->scroll_to(0, 0);
    scroll_->redraw();
  }
  void accept(const std::string &icon) {
    if (icon.empty()) return;
    chosen_ = icon;
    hide();
  }
  void ask_file() {
    FileQuestion question;
    question.title = _("Picture of the program");
    question.filters = {{_("Pictures"), {"*.png", "*.svg", "*.jpg", "*.jpeg", "*.gif", "*.bmp"}}};
    question.parent = id_of(*this);
    asking_ = ask_for_files(question, [this](const FileAnswer &answer, bool worked) {
      const auto old = std::move(asking_);
      if (!worked) return n_alert("%s", _("The file manager can't be started."));
      if (answer.files.empty()) return;
      N_Shared_Image *picture = N_Shared_Image::get(answer.files[0].c_str());
      const bool good = picture && picture->w() > 0 && picture->h() > 0;
      if (picture) picture->release();
      if (!good) return n_alert("%s", _("This file is no picture that can be shown."));
      accept(answer.files[0].string());
    });
  }

  const std::vector<Picture> own_, others_;
  N_Search_Input *search_ = nullptr;
  N_Scroll *scroll_ = nullptr;
  PictureGrid *grid_ = nullptr;
  N_Return_Button *yes_ = nullptr;
  std::unique_ptr<Command> asking_;
  std::optional<std::string> chosen_;
};

// Shows the picture of the program; a click is for another one.
class IconKey : public N_Button {
 public:
  IconKey(int x, int y, int w, int h) : N_Button(x, y, w, h) {}  // without a label: what is on it has places of its own
  void icon(const std::string &name) {
    name_ = name;
    redraw();
  }
  const std::string &icon() const { return name_; }
  void natural_size(int &width, int &height) override {
    n_font(labelfont(), labelsize());
    width = 4 * kInset + kIcon + static_cast<int>(n_width(text_.c_str()));
    height = kIcon + 2 * kInset;
  }

 protected:
  void draw() override {
    N_Button::draw();
    const int sink = value() ? 2 : 0, left = x() + 2 * kInset + kIcon;
    N_Image *picture = find_icon(name_, kIcon);
    if (!picture) picture = generic_icon(kIcon);
    if (picture) picture->draw(x() + kInset + (kIcon - picture->w()) / 2, y() + (h() - picture->h()) / 2 + sink);
    n_font(labelfont(), labelsize());
    n_color(labelcolor());
    n_draw(text_.c_str(), left, y() + sink, x() + w() - left - kInset, h(), NTK_ALIGN_LEFT | NTK_ALIGN_CLIP, nullptr, 0);
  }

 private:
  static constexpr int kIcon = 48, kInset = 10;
  const std::string text_ = _("Choose a picture…");
  std::string name_;
};

// A line to write in, with a key beside it to find a file.
class CommandField : public N_Row {
 public:
  CommandField(int, int, int, int) : N_Row() {
    line_ = new N_Input(0, 0, 0, 0);
    grow(line_);
    auto *key = new N_Button(0, 0, 0, 0, _("Browse…"));
    key->on([this] { browse(); });
    end();
  }
  N_Input &line() { return *line_; }

 private:
  void browse() {
    FileQuestion question;
    question.title = _("Program to start");
    if (const N_Window *around = top_window()) question.parent = id_of(*around);
    asking_ = ask_for_files(question, [this](const FileAnswer &answer, bool worked) {
      const auto old = std::move(asking_);
      if (!worked) return n_alert("%s", _("The file manager can't be started."));
      if (answer.files.empty()) return;
      if (const auto command = quoted_command(answer.files[0])) line_->value(command->c_str());
    });
  }
  N_Input *line_;
  std::unique_ptr<Command> asking_;
};

bool is_blank(const std::string &text) { return text.find_first_not_of(" \t") == std::string::npos; }

// What is wrong with it, or nothing.
std::string complaint(const ProgramFields &fields) {
  if (is_blank(fields.name)) return _("The program needs a name.");
  const std::vector<std::string> command = split_command(fields.exec, App{}, "");
  if (command.empty()) return _("There is no command, or a quotation mark is missing.");
  if (!has_program(command[0])) return nde::format(_("There is no program %s, or it can't be started."), printable(command[0]));
  std::error_code error;
  if (!fields.folder.empty() && !std::filesystem::is_directory(fields.folder, error)) return _("This folder isn't there.");
  return {};
}

enum class Answer { None, Save, Back };

// Shows the fields and takes what the user makes of them. `back`: the text of a key for Answer::Back, or empty.
Answer ask(const char *title, const char *accept, const std::string &back, const Apps &apps, const std::string &first_icon, const char *program,
           ProgramFields &fields) {
  N_Group::current(nullptr);
  Form form(title, program);
  auto *icon = form.add<IconKey>(_("Picture"));
  icon->icon(fields.icon);
  auto *name = form.add<N_Input>(_("Name"));
  name->value(fields.name.c_str());
  auto *comment = form.add<N_Input>(_("Description"));
  comment->value(fields.comment.c_str());
  auto *command = form.add<CommandField>(_("Command"));
  command->line().value(fields.exec.c_str());
  command->line().copy_tooltip(_("%f and %u stand for a file that it opens, %F and %U for several"));
  auto *folder = form.add<N_Input>(_("Start in the folder"));
  folder->value(fields.folder.c_str());
  auto *terminal = new N_Switch(0, 0, 0, 0);
  terminal->copy_label(_("It needs a terminal"));
  terminal->value(fields.terminal ? 1 : 0);
  form.add_wide(terminal);
  auto *listed = new N_Switch(0, 0, 0, 0);
  listed->copy_label(_("Show it among the programs"));
  listed->value(fields.listed ? 1 : 0);
  form.add_wide(listed);
  Answer answer = Answer::None;
  if (!back.empty()) {
    auto *key = new N_Button(0, 0, 0, 0);
    key->copy_label(back.c_str());
    key->on([&answer, &form] {
      answer = Answer::Back;
      form.hide();
    });
    form.add_wide(key);
  }
  form.add_hint("");
  icon->on([&] {
    if (const auto chosen = choose_icon(apps, icon->icon(), first_icon, program)) icon->icon(*chosen);
  });
  name->take_focus();
  name->insert_position(name->size(), 0);  // typing makes another one
  ProgramFields now;
  const bool accepted = form.run(accept, [&] {
    now = {.name = name->value(), .comment = comment->value(), .icon = icon->icon(), .exec = command->line().value(), .folder = folder->value(),
           .terminal = terminal->value() != 0, .listed = listed->value() != 0};
    const std::string wrong = complaint(now);
    form.hint(wrong);
    return wrong.empty();
  });
  if (!accepted) return answer;
  fields = now;
  return Answer::Save;
}

// The user's file may go, so the program gets a copy of it. True if there is one, or none is needed.
bool take_picture(ProgramFields &fields, const std::string &before) {
  if (fields.icon == before || !fields.icon.starts_with('/')) return true;
  const auto kept = keep_picture(fields.icon);
  if (!kept) return false;
  fields.icon = kept->string();
  return true;
}

}  // namespace

std::optional<std::string> choose_icon(const Apps &apps, const std::string &now, const std::string &first, const char *program) {
  N_Group::current(nullptr);
  IconChooser chooser(apps, now, first, program);
  return chooser.run();
}

bool edit_program(const Apps &shared, const App &given, const char *program) {
  const Apps apps = shared;  // both may be read again while the window is open
  const App app = given;
  const AppContext context = AppContext::from_environment();
  const ProgramFields before = fields_of(app);
  const ProgramFields former = former_fields(app, context);
  const bool own = is_own_program(app.id);
  const std::string back = own ? _("Delete this program") : app.changed ? _("Back to how it was before all changes") : "";
  ProgramFields fields = before;
  const std::string title = nde::format(_("Edit %s"), printable(app.name));
  switch (ask(title.c_str(), _("Save"), back, apps, former.icon, program, fields)) {
    case Answer::None: return false;
    case Answer::Back:
      if (own && n_choice(_("Delete %s from the programs?"), _("Cancel"), _("Delete"), nullptr, printable(app.name).c_str()) != 1) return false;
      if (own ? delete_program(app) : restore_program(app)) {
        forget_picture(before.icon);
        return true;
      }
      n_alert("%s", _("The program can't be changed."));
      return false;
    case Answer::Save: break;
  }
  if (fields == before) return false;
  if (!take_picture(fields, before.icon) || !save_program(app, fields, context)) {
    n_alert("%s", _("The program can't be changed."));
    return false;
  }
  if (fields.icon != before.icon) forget_picture(before.icon);
  return true;
}

std::optional<std::string> new_program(const Apps &shared, const char *program) {
  const Apps apps = shared;
  ProgramFields fields;
  fields.icon = "nexo-program-star";
  if (ask(_("New program"), _("Add"), "", apps, "", program, fields) != Answer::Save) return std::nullopt;
  auto id = take_picture(fields, "") ? add_program(fields) : std::nullopt;
  if (!id) n_alert("%s", _("The program can't be added."));
  return id;
}

}  // namespace nde
