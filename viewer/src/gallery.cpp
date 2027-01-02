// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "gallery.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <system_error>
#include <utility>

#include "addresses.hpp"
#include "apps.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "lines.hpp"
#include "menus.hpp"
#include "path_bar.hpp"
#include "pictures.hpp"
#include "places.hpp"
#include "side_list.hpp"
#include "system_info.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kGap = 12, kKey = 36, kIcon = 18, kSide = 200, kStatus = 24;
constexpr int kLeastWithSide = 700;  // below that the pictures need the room
constexpr int kUsualHeight = 600;    // a list that begins with less than its frame has no room for lines later
constexpr double kLookAgain = 1;     // costs one look at a time

std::string pictures_text(std::size_t count) {
  constexpr std::size_t kMost = 1'000'000'000;
  const auto shown = static_cast<int>(std::min(count, kMost));
  return nde::format(ngettext("%d picture", "%d pictures", static_cast<unsigned long>(shown)), shown);
}

// The folders and the pictures; how many are in each of the folders.
Listing list_pictures(const fs::path &folder, const nde::MimeTypes &types, bool hidden, bool far) {
  Listing listing = list_folder(folder, types, false);
  std::erase_if(listing.items, [hidden](const Item &item) { return (item.hidden && !hidden) || (!item.folder && !is_picture(item.path)); });
  for (Item &item : listing.items)
    if (const std::size_t count = item.folder && !far ? count_pictures(item.path) : 0) item.note = pictures_text(count);
  // As the keys go through them later.
  std::ranges::sort(listing.items, [](const Item &a, const Item &b) { return a.folder != b.folder ? a.folder : comes_before(a.name, b.name); });
  return listing;
}

fs::path home_folder() {
  const char *home = std::getenv("HOME");
  return home && *home == '/' ? fs::path(home).lexically_normal() : fs::path("/");
}

std::vector<UserFolder> folders_of_user(const fs::path &home) {
  return user_folders(nde::config_folders().front() / "user-dirs.dirs", home);
}

}  // namespace

Gallery::Gallery(const nde::MimeTypes &types, Host host)
    : N_Group(0, 0, 10, 10), types_(types), host_(std::move(host)), options_(read_options(nde::config_file("files.conf"))), home_(home_folder()),
      drives_([this] { fill_places(); }) {
  options_.pictures = Pictures::Everywhere;  // they are what one came for
  options_.picture_size = 0;
  options_.look = {.layout = Layout::Icons, .zoom = static_cast<int>(kIconSizes.size()) - 1};
  use_texts_of(options_);
  side_ = new nde::SideList(0, 0, kSide, kUsualHeight, [this](int index) { go_side(index); });
  back_key_ = add_key("go-previous-symbolic", _("Back"), [this] { back(); });
  up_key_ = add_key("go-up-symbolic", _("To the folder above"), [this] { up(); });
  path_ = new PathBar(0, 0, 10, kKey, [this](const fs::path &path) { go_typed(path); });
  files_key_ = add_key("system-file-manager-symbolic", _("Show in the file manager"), [this] {
    const std::vector<Item> items = view_->selected();
    host_.show_in_files(items.size() == 1 && !items[0].folder ? items[0].path : folder_);
  });
  view_ = new FileView(0, 0, 10, 10,
                       {.used = [] {},
                        .open = [this] { open_selected(); },
                        .open_aside = [](const Item &) {},
                        .menu = [this](int x, int y) { open_menu(x, y); },
                        .selected = [this] { tell(); },
                        .sort = [](Sort) {},
                        .rename = [this](const Item &item, const std::string &name) { rename(item, name); },
                        .drop = [this](const std::vector<fs::path> &files, const fs::path &) { dropped(files); }},
                       types_, options_);
  view_->set_look(options_.look);
  status_ = new N_Box(0, 0, 10, kStatus);
  status_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  status_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  status_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  end();
  resizable(nullptr);
  box(NTK_FLAT_BOX);  // or the cards lie on the window's ground, which can have their own colour
  color(N_Relief::color(RELIEF_GROUND));
  fill_places();
  Ntk::add_timeout(kLookAgain, on_look, this);
}

Gallery::~Gallery() {
  Ntk::remove_timeout(on_look, this);
  task_.cancel();
}

N_Button *Gallery::add_key(const char *icon, const char *name, std::function<void()> press) {
  auto *key = new N_Button(0, 0, kKey, kKey);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  key->image(nde::first_icon({icon, "folder-symbolic"}, kIcon));
  key->deimage(nde::first_icon({icon}, kIcon, N_Relief::color(RELIEF_LINE)));
  key->tooltip(name);
  key->visible_focus(0);  // the pictures keep the keyboard
  key->on(std::move(press));
  return key;
}

void Gallery::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  const bool side = pw >= kLeastWithSide;
  side ? side_->show() : side_->hide();
  side_->resize(px + kGap, py + kGap, kSide, ph - 2 * kGap);
  const int left = px + kGap + (side ? kSide + kGap : 0), right = px + pw - kGap, top = py + kGap;
  back_key_->resize(left, top, kKey, kKey);
  up_key_->resize(left + kKey + 2, top, kKey, kKey);
  files_key_->resize(right - kKey, top, kKey, kKey);
  const int path = up_key_->x() + kKey + 8;
  path_->resize(path, top, std::max(files_key_->x() - 8 - path, 10), kKey);
  const int below = top + kKey + kGap, foot = py + ph - kStatus - 4;
  view_->resize(left, below, right - left, std::max(foot - 4 - below, 10));
  status_->resize(left + 4, foot, right - left - 4, kStatus);
}

// --- places --------------------------------------------------------------------

void Gallery::fill_places() {
  if (!side_) return;
  side_->clear_places();
  side_places_.clear();
  const auto add = [this](const std::string &name, const std::vector<std::string> &icons, SidePlace place) {
    side_->add_place(name, icons);
    side_places_.push_back(std::move(place));
  };
  side_->add_heading(_("Places"));
  std::vector<UserFolder> folders = folders_of_user(home_);
  std::ranges::stable_partition(folders, [](const UserFolder &folder) { return folder.kind == "PICTURES"; });
  for (const UserFolder &folder : folders)
    if (folder.kind != "MUSIC") add(folder_name(folder.kind), {folder_icon(folder.kind), "folder-symbolic"}, {folder.path});
  add(_("Home"), {"user-home-symbolic", "go-home-symbolic", "folder-symbolic"}, {home_});
  const auto bookmarks = read_bookmarks(bookmarks_file());
  if (!bookmarks.empty()) side_->add_heading(_("Bookmarks"));
  for (const auto &[path, name] : bookmarks) add(name.empty() ? shown_name(path) : nde::printable(name), {"folder-symbolic"}, {path});
  side_->add_heading(_("Devices"));
  add(_("File system"), {"drive-harddisk-symbolic", "folder-symbolic"}, {"/"});
  for (const nde::Drive &drive : drives_.all())
    add(nde::printable(!drive.name.empty() ? drive.name : !drive.model.empty() ? drive.model : nde::size_text(drive.size)),
        {drive.removable ? "drive-removable-media-symbolic" : "drive-harddisk-symbolic", "folder-symbolic"}, {drive.place, drive.id});
  tell();
}

void Gallery::go_side(int index) {
  if (index < 0 || static_cast<std::size_t>(index) >= side_places_.size()) return;
  const SidePlace place = side_places_[static_cast<std::size_t>(index)];
  if (!place.folder.empty()) return go(place.folder);
  drives_.mount(place.drive, [this, alive = std::weak_ptr<int>(alive_)](const std::string &where) {
    if (alive.expired()) return;
    if (!where.empty()) return go(where);
    tell();
    n_alert("%s", _("This disk can't be mounted."));
  });
}

// --- going somewhere -----------------------------------------------------------

void Gallery::visit_first() {
  const std::vector<UserFolder> folders = folders_of_user(home_);
  const auto it = std::ranges::find(folders, "PICTURES", &UserFolder::kind);
  visit(it == folders.end() ? home_ : it->path);
}

void Gallery::visit(const fs::path &folder, const fs::path &select) {
  select_next_.clear();
  if (!select.empty()) select_next_.insert(select);
  if (folder != folder_) {
    folder_ = folder;
    view_->set_nothing("");
    view_->set_items({});
    view_->to_top();
    view_->set_far(is_remote(folder));
    path_->show_folder(folder);
  }
  load();
  tell();
  host_.went();
}

void Gallery::go(const fs::path &folder) {
  if (folder != folder_) back_.push_back(folder_);
  visit(folder);
  use();
}

void Gallery::go_typed(const fs::path &typed) {
  std::error_code error;
  fs::path path = (folder_ / typed).lexically_normal();
  if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();
  if (fs::is_directory(path, error)) return go(path);
  if (fs::is_regular_file(path, error)) return host_.open(path);
  n_alert(_("There is no %s."), nde::printable(path.string()).c_str());
}

void Gallery::back() {
  if (back_.empty()) return;
  const fs::path from = folder_, to = back_.back();
  back_.pop_back();
  visit(to, from);
}

void Gallery::up() {
  const fs::path from = folder_;
  if (from == from.parent_path()) return;
  back_.push_back(from);
  visit(from.parent_path(), from);
}

void Gallery::use() { view_->take_focus(); }

// --- what is there

void Gallery::load() {
  task_.cancel();
  std::error_code error;
  const bool far = is_remote(folder_);  // where even a look at the time may take long
  if (!far) time_ = fs::last_write_time(folder_, error);  // before it is read, to see what changes meanwhile
  task_ = N_Task::run([folder = folder_, &types = types_, hidden = options_.hidden, far] { return list_pictures(folder, types, hidden, far); },
                      [this](Listing listing) { loaded(std::move(listing)); }, this);
}

void Gallery::loaded(Listing listing) {
  view_->set_nothing(listing.error ? nde::format(_("This folder can't be read: %s"), std::string(std::strerror(listing.error)))
                                   : std::string(_("There are no pictures in this folder.")));
  view_->set_items(std::move(listing.items));
  if (!select_next_.empty()) view_->select(std::exchange(select_next_, {}));
  tell();
}

void Gallery::on_look(void *data) {
  auto *self = static_cast<Gallery *>(data);
  Ntk::repeat_timeout(kLookAgain, on_look, data);
  if (!self->visible() || self->folder_.empty() || is_remote(self->folder_)) return;
  std::error_code error;
  const auto time = fs::last_write_time(self->folder_, error);
  if (!error && time != self->time_) return self->load();
  if (error != std::errc::no_such_file_or_directory) return;
  fs::path up = self->folder_;  // it was removed, or its disk was taken out
  while (up != up.parent_path() && !fs::exists(up, error)) up = up.parent_path();
  self->visit(up);
}

void Gallery::tell() {
  // A folder may be there twice, as a place and a bookmark: the one that was pressed stays.
  const int now = side_->current();
  if (now < 0 || static_cast<std::size_t>(now) >= side_places_.size() || side_places_[static_cast<std::size_t>(now)].folder != folder_) {
    const auto it = std::ranges::find(side_places_, folder_, &SidePlace::folder);
    side_->choose(it == side_places_.end() || folder_.empty() ? -1 : static_cast<int>(it - side_places_.begin()));
  }
  back_.empty() ? back_key_->deactivate() : back_key_->activate();
  folder_ == folder_.parent_path() ? up_key_->deactivate() : up_key_->activate();
  const auto count = std::ranges::count(view_->items(), false, &Item::folder);
  std::string text = pictures_text(static_cast<std::size_t>(count));
  const std::vector<Item> chosen = view_->selected();
  if (chosen.size() == 1 && !chosen[0].folder)
    text = nde::printable(chosen[0].name) + "   " + bytes_text(chosen[0].size) + "   " + time_text(chosen[0].time);
  status_->copy_label(text.c_str());
  redraw();
}

// --- what is done with it

void Gallery::open_selected() {
  const std::vector<Item> items = view_->selected();
  if (items.size() == 1) return items[0].folder ? go(items[0].path) : host_.open(items[0].path);
  std::vector<fs::path> pictures;
  for (const Item &item : items)
    if (!item.folder) pictures.push_back(item.path);
  if (!pictures.empty()) host_.open_only(std::move(pictures));
}

void Gallery::open_menu(int x, int y) {
  const std::vector<Item> items = view_->selected();
  const auto icon = [](const char *name) { return nde::first_icon({name}, nde::kMenuIcon); };
  nde::Menu menu;
  if (!items.empty()) {
    menu.add(_("Open"), [this] { open_selected(); }, icon("document-open-symbolic"));
  }
  const bool one = items.size() == 1, picture = one && !items[0].folder;
  if (picture) {
    host_.add_open_with(menu, items[0].path);
    if (host_.edit) menu.add(_("Edit the picture…"), [this, path = items[0].path] { host_.edit(path); }, icon("document-edit-symbolic"));
  }
  if (!items.empty()) menu.divider();
  menu.add(_("Show in the file manager"), [this, path = one ? items[0].path : folder_] { host_.show_in_files(path); }, icon("folder-open-symbolic"));
  if (picture && host_.as_background)
    menu.add(_("Use as background"), [this, path = items[0].path] { host_.as_background(path); }, icon("preferences-desktop-wallpaper-symbolic"));
  if (one) menu.add(_("Rename…"), [this, path = items[0].path] { view_->ask_name(path); }, icon("document-edit-symbolic"));
  if (!items.empty()) {
    menu.divider();
    menu.add(_("Move to the trash"), [this] { trash_selected(); }, icon("user-trash-symbolic"));
  }
  menu.show_at(x, y, 1, 1);
}

void Gallery::rename(const Item &item, const std::string &name) {
  if (const int error = nde::rename_file(item.path, name))
    n_alert(_("\"%s\" can't be renamed: %s"), nde::printable(item.name).c_str(), std::strerror(error));
  else select_next_ = {item.path.parent_path() / name};
  load();
}

void Gallery::trash_selected() {
  for (const Item &item : view_->selected())
    if (const int error = nde::move_to_trash(item.path, nde::data_folders().front())) {
      n_alert(_("\"%s\" can't be moved to the trash: %s"), nde::printable(item.name).c_str(), std::strerror(error));
      break;
    }
  load();
}

void Gallery::dropped(const std::vector<fs::path> &files) {
  std::error_code error;
  if (files.size() > 1) return host_.open_only(files);
  if (files.size() == 1) fs::is_directory(files[0], error) ? go(files[0]) : host_.open(files[0]);
}

void Gallery::zoom(int by) {
  options_.look.zoom = std::clamp(options_.look.zoom + by, 0, static_cast<int>(kIconSizes.size()) - 1);
  view_->set_look(options_.look);
}

bool Gallery::press_key() {
  if (dynamic_cast<N_Input *>(Ntk::focus())) return false;  // a name or a path is typed
  const int key = Ntk::event_key();
  const bool alt = Ntk::event_alt() != 0;
  if (Ntk::event_ctrl()) {
    if (key == '+' || key == '=' || key == NTK_KP + '+') zoom(1);
    else if (key == '-' || key == NTK_KP + '-') zoom(-1);
    else if (key == 'a') view_->select_all();
    else if (key == 'l') path_->edit();
    else return false;
    return true;
  }
  if (key == NTK_BackSpace || (alt && key == NTK_Up)) up();
  else if (alt && key == NTK_Left) back();
  else if (alt) return false;
  else if (key == NTK_Delete) trash_selected();
  else if (key == NTK_F + 5) load();
  else if (key == NTK_F + 2 && view_->selected().size() == 1) view_->ask_name(view_->selected()[0].path);
  else if (std::string_view(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())) == "/") path_->edit("/");
  else return false;
  return true;
}

}  // namespace nexo
