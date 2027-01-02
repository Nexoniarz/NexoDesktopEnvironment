// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The start screen's groups of tiles, and bookmarks of folders and addresses.
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <utility>

#include "ask_for_files.hpp"
#include "bookmarks.hpp"
#include "file_work.hpp"
#include "form.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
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
