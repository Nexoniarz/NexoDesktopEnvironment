// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The search on the start screen: programs, files, and what Flatpak could install.
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"
#include "run_app.hpp"
#include "settings_client.hpp"
#include "start_screen.hpp"
#include "text.hpp"

namespace nde {

namespace {

// Not as any program's entry can be named.
constexpr const char *kFile = "nexo:file:", *kStore = "nexo:store:";
constexpr int kIcon = 28;

const std::string kEnding = ".desktop";

std::string program_of(const App &app) { return app.id.ends_with(kEnding) ? app.id.substr(0, app.id.size() - kEnding.size()) : std::string(); }

}  // namespace

void StartScreen::look_for_more() {
  finder_.look(search_->value(), host_.wants(kStartFiles), host_.wants(kStartStore) && has_flatpak());
}

void StartScreen::found_more() {
  if (!shown() || view_ != View::Found) return;
  if (menu_open_) {
    fill_later_ = true;
    return;
  }
  const auto *tile = dynamic_cast<const AppTile *>(Ntk::focus());
  const std::string focused = tile ? tile->id : "";
  fill();
  for (AppTile *now : tiles_)
    if (!focused.empty() && now->id == focused) now->take_focus();
}

void StartScreen::fill_found() {
  const std::string wanted = plain(search_->value());
  std::vector<const App *> first, others;  // names that begin with it come first
  for (const auto &[id, app] : apps_.all()) {
    if (!app.listed) continue;
    const auto at = plain(app.name).find(wanted);
    if (at == 0) first.push_back(&app);
    else if (at != std::string::npos || plain(app.comment).find(wanted) != std::string::npos ||
             (!app.command.empty() && plain(app.command[0]).find(wanted) != std::string::npos))
      others.push_back(&app);
  }
  const auto by_name = [](const App *a, const App *b) { return std::strcoll(a->name.c_str(), b->name.c_str()) < 0; };
  std::ranges::sort(first, by_name);
  std::ranges::sort(others, by_name);
  first.insert(first.end(), others.begin(), others.end());

  found_.clear();
  for (const FoundFile &file : finder_.files()) {
    App &app = found_.emplace_back();
    app.id = kFile + std::to_string(&file - finder_.files().data());
    app.name = printable(file.path.filename().string());
    app.comment = short_place(file.path.parent_path());
    const auto icon = std::ranges::find_if(file.icons, [](const std::string &name) { return find_icon(name, kIcon) != nullptr; });
    if (icon != file.icons.end()) app.icon = *icon;
  }
  const std::size_t files = found_.size();
  for (const StoreProgram &program : finder_.store()) {
    if (apps_.get(program.id + kEnding)) continue;  // it is here
    App &app = found_.emplace_back();
    app.id = kStore + program.id;
    app.name = printable(program.name);
    app.comment = program.about;
    app.icon = store_icon(program);
  }
  std::vector<std::pair<std::string, std::vector<const App *>>> groups;
  if (!first.empty()) groups.emplace_back("", std::move(first));
  const auto add = [&](const char *name, std::size_t from, std::size_t to) {
    if (from == to) return;
    groups.emplace_back(name, std::vector<const App *>());
    for (std::size_t i = from; i < to; ++i) groups.back().second.push_back(&found_[i]);
  };
  add(_("Files"), 0, files);
  add(_("To install"), files, found_.size());
  if (!groups.empty()) return fill_list(groups);
  constexpr int kWide = 400;
  add_heading(finder_.busy() ? _("Searching…") : _("Nothing found"), kStartMargin, board_->y(), kWide);
}

const App *StartScreen::found(const std::string &id) const {
  const auto it = std::ranges::find(found_, id, &App::id);
  return it == found_.end() ? nullptr : &*it;
}

void StartScreen::open_found(const std::string &id) {
  const App *app = found(id);
  if (!app) return;
  if (id.starts_with(kStore)) {
    const auto &all = finder_.store();
    const auto program = std::ranges::find(all, id.substr(std::strlen(kStore)), &StoreProgram::id);
    if (program != all.end()) open_store(*program, app->icon, false);
    return;
  }
  const auto number = static_cast<std::size_t>(app - found_.data());  // the files are the first ones
  if (number >= finder_.files().size()) return;
  const FoundFile file = finder_.files()[number];
  close();
  open_file(apps_, file.path, file.type);
}

bool StartScreen::found_menu(Menu &menu, const std::string &id) {
  const App *app = found(id);
  if (!app) return false;
  const bool store = id.starts_with(kStore);
  menu.add(store ? _("Information and installation…") : _("Open"), store ? "system-software-install-symbolic" : "document-open-symbolic",
           [this, id] { open_found(id); });
  if (store) return true;
  const auto number = static_cast<std::size_t>(app - found_.data());
  if (number >= finder_.files().size()) return true;
  menu.add(_("Open the folder it is in"), "folder-open-symbolic", [this, folder = finder_.files()[number].path.parent_path()] {
    close();
    open_file(apps_, folder, "inode/directory");
  });
  return true;
}

void StartScreen::open_store(const StoreProgram &program, const std::string &icon, bool installed) {
  close();  // the window would be behind it
  N_Group::current(nullptr);
  store_window_ = std::make_unique<StoreWindow>(program, icon, installed,
                                                StoreWindow::Host{.changed = [this] { host_.reload(); },
                                                                  .start = [this, id = program.id + kEnding] {
                                                                    if (const App *app = apps_.get(id)) host_.start(*app);
                                                                  }});
  store_window_->open();
}

// Programs that Flatpak has installed can go the same way.
void StartScreen::add_store_entry(Menu &menu, const App &app) {
  const std::string id = program_of(app);
  const bool from_store = !app.command.empty() && std::filesystem::path(app.command[0]).filename() == "flatpak";
  if (!from_store || !is_flatpak_id(id)) return;
  menu.add(_("Information and removal…"), "help-about-symbolic", [this, program = StoreProgram{id, app.name, app.comment, {}, {}, {}}, icon = app.icon] {
    open_store(program, icon, true);
  });
}

}  // namespace nde
