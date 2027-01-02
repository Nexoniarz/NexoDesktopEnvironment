// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The start screen's groups of tiles, bookmarks of folders and addresses, and changing programs.
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <utility>
#include <vector>

#include "ask_for_files.hpp"
#include "bookmarks.hpp"
#include "entries.hpp"
#include "file_work.hpp"
#include "form.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "program_editor.hpp"
#include "program_entry.hpp"
#include "start_screen.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr std::size_t kLongestName = 200;  // bytes
constexpr const char *kProgram = "nexo-taskbar";

std::filesystem::path bookmark_folder_of_user() { return data_folders().front() / "applications"; }

std::string group_label(const std::string &group) { return group.empty() ? std::string(_("Without a name")) : printable(group); }

}  // namespace

void StartScreen::add_group_menu(Menu &menu, const std::string &id, const std::function<void()> &keep) {
  const Tile *tile = settings_.find(id);
  if (!tile) return;
  menu.begin(_("Group"), first_icon({"view-grid-symbolic", "view-app-grid-symbolic"}, kMenuIcon));
  const std::size_t now = tile->group, count = settings_.groups.size();
  for (std::size_t i = 0; i < count; ++i)
    menu.add_check(group_label(settings_.groups[i]), i == now, [this, id, i, keep] {
      settings_.put_into(id, i);
      keep();
    });
  menu.divider();
  menu.add(_("New group…"), "list-add-symbolic", [this, id, count] {
    settings_.put_into(id, count);
    fill();
    // It is the last one, unless the tile was alone in the one before.
    ask_group_name(settings_.find(id)->group);
  });
  menu.end();
}

void StartScreen::group_menu(std::size_t group, const N_Widget &at) {
  if (editing_ || name_) return;
  Menu menu;
  menu.add(_("Rename…"), "document-edit-symbolic", [this, group] { ask_group_name(group); });
  if (group > 0)
    menu.add(_("Join with the group before"), "go-previous-symbolic", [this, group] {
      for (Tile &tile : settings_.tiles)
        if (tile.group == group) tile.group = group - 1;
      settings_.tidy();
      store();
      fill();
    });
  open_menu(menu, at);
}

// In its place, as names of files on the desktop.
void StartScreen::ask_group_name(std::size_t group) {
  if (group >= settings_.groups.size() || group >= heads_.size()) return;
  end_naming(false);
  if (settings_.groups[group].empty()) {
    settings_.groups[group] = _("New group");  // so that there is room for it
    fill();
  }
  named_ = group;
  N_Button *head = heads_[group];
  if (head->x() < kStartMargin || head->x() + head->w() > w()) scroll_to(left_[head] - kStartMargin);
  N_Group *before = N_Group::current();
  board_->begin();
  name_ = new N_Input(head->x(), head->y(), head->w(), head->h());
  board_->end();
  N_Group::current(before);
  left_[name_] = left_[head];
  name_->value(settings_.groups[group].c_str());
  name_->maximum_size(static_cast<int>(kLongestName));
  name_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  name_->on([this] { end_naming(true); });
  head->hide();
  name_->take_focus();
  name_->insert_position(name_->size(), 0);
  redraw();
}

void StartScreen::end_naming(bool take) {
  if (!name_) return;
  if (const std::string name = name_->value(); take && named_ < settings_.groups.size()) settings_.groups[named_] = name;
  store();
  fill();  // it takes the field away
  search_->take_focus();
}

void StartScreen::remove(const std::string &id) {
  settings_.toggle(id);
  remove_bookmark(bookmark_folder_of_user(), id);
}

void StartScreen::edit_app(const std::string &id) {
  const App *app = apps_.get(id);
  if (!app) return;
  const View view = view_;
  const std::string searched = search_->value();
  close();  // the form would be behind it
  if (edit_program(apps_, *app, kProgram)) host_.reload();
  open();
  search_->value(searched.c_str());
  if (view != View::Tiles) show_view(view);
}

void StartScreen::make_app() {
  close();
  const auto id = new_program(apps_, kProgram);
  if (id) {
    host_.reload();
    settings_.toggle(*id);
    store();
  }
  open();
}

// Those that the user has put away. Others that don't want to be seen aren't for people.
void StartScreen::add_hidden_menu(Menu &menu) {
  std::vector<const App *> hidden;
  for (const auto &[id, app] : apps_.all())
    if (app.no_display && app.for_us && !is_bookmark(id) && (app.changed || is_own_program(id))) hidden.push_back(&app);
  if (hidden.empty()) return;
  menu.begin(_("Show a hidden program"), first_icon({"view-reveal-symbolic", "view-visible-symbolic"}, kMenuIcon));
  for (const App *app : hidden)
    menu.add(printable(app->name), [this, app] {
      ProgramFields fields = fields_of(*app);
      fields.listed = true;
      if (!save_program(*app, fields, AppContext::from_environment())) return n_alert("%s", _("The program can't be changed."));
      host_.reload();
      fill();
    }, find_icon(app->icon, kMenuIcon));
  menu.end();
}

void StartScreen::add_start_switch(Menu &menu, const App &app) const {
  const std::vector<StartEntry> entries = start_entries(AppContext::from_environment());
  const auto entry = std::ranges::find_if(entries, [&app](const StartEntry &e) { return e.app.id == app.id; });
  const bool there = entry != entries.end(), on = there && entry->on;
  menu.add_check(_("Start with the desktop"), on, [app, there, on] {
    if (!(there ? set_start_entry(app.id, !on) : add_start_entry(app))) n_alert("%s", _("The choice can't be saved."));
  });
}

void StartScreen::bookmark_folder() {
  close();  // the window with the folders would be behind it
  FileQuestion question;
  question.kind = FileQuestion::Kind::Folder;
  question.title = _("Bookmark of a folder");
  file_window_ = ask_for_files(question, [this](const FileAnswer &answer, bool worked) {
    const auto old = std::move(file_window_);
    if (!worked) return n_alert("%s", _("The file manager can't be started."));
    if (answer.files.empty()) return open();
    const std::filesystem::path &folder = answer.files[0];
    keep_bookmark(folder.has_filename() ? folder.filename().string() : folder.string(), file_address(folder));
  });
}

void StartScreen::bookmark_address() {
  close();
  N_Group::current(nullptr);
  Form form(_("Bookmark of an address"), kProgram);
  auto *address = form.add<N_Input>(_("Address"));
  auto *name = form.add<N_Input>(_("Name"));
  form.add_hint("");
  address->take_focus();
  std::string good;
  const bool accepted = form.run(_("Add"), [&] {
    good = nde::bookmark_address(address->value());
    form.hint(good.empty() ? _("This is no address. One is \"https://example.org\", for example.") : "");
    return !good.empty();
  });
  if (!accepted) return open();
  std::string shown_name = name->value();
  if (shown_name.find_first_not_of(' ') == std::string::npos) {
    const auto start = good.find("://");
    shown_name = good.substr(start == std::string::npos ? 0 : start + 3);
  }
  keep_bookmark(shown_name, good);
}

void StartScreen::keep_bookmark(const std::string &name, const std::string &address) {
  const auto id = add_bookmark(bookmark_folder_of_user(), name, address);
  if (!id) return n_alert("%s", _("The bookmark can't be saved."));
  host_.reload();
  settings_.toggle(*id);
  store();
  open();
}

}  // namespace nde
