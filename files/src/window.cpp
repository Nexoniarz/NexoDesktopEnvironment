// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Input.H>
#include <NTK/N_Progress.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "menus.hpp"
#include "path_bar.hpp"
#include "properties.hpp"
#include "run_app.hpp"
#include "side_list.hpp"
#include "system_info.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 980, kHeight = 640, kLeastWidth = 620, kLeastHeight = 360;
constexpr int kGap = 12, kKey = 36, kSide = 210, kStatus = 24, kJob = 40;
// Every system has another way to follow a folder; a look at its time costs nothing.
constexpr double kLookAgain = 1;
constexpr double kProgressAgain = 0.15;

constexpr std::array<std::pair<Sort, const char *>, 4> kSorts{
    {{Sort::Name, "name"}, {Sort::Size, "size"}, {Sort::Type, "type"}, {Sort::Time, "time"}}};

std::string shown_name(const fs::path &path) {
  return nde::printable(path.has_filename() ? path.filename().string() : path.string());
}

// GTK's list: "file:///home/me/Music Songs", the name if it has one.
std::vector<std::pair<fs::path, std::string>> read_bookmarks(const fs::path &file) {
  std::vector<std::pair<fs::path, std::string>> out;
  std::ifstream in(file);
  constexpr std::size_t kMost = 100;
  for (std::string line; std::getline(in, line) && out.size() < kMost;) {
    const auto space = line.find(' ');
    const auto files = nde::files_from_addresses(line.substr(0, space));
    if (!files.empty()) out.emplace_back(files[0], space == std::string::npos ? "" : line.substr(space + 1));
  }
  return out;
}

std::vector<fs::path> paths_of(const std::vector<Item> &items) {
  std::vector<fs::path> out;
  for (const Item &item : items) out.push_back(item.path);
  return out;
}

struct Kind {
  std::string_view name;
  const char *icon;
};

std::string folder_name(std::string_view kind) {
  if (kind == "DESKTOP") return _("Desktop");
  if (kind == "DOCUMENTS") return _("Documents");
  if (kind == "DOWNLOAD") return _("Downloads");
  if (kind == "MUSIC") return _("Music");
  if (kind == "PICTURES") return _("Pictures");
  return _("Videos");
}

const char *folder_icon(std::string_view kind) {
  constexpr std::array<Kind, 5> kIcons{{{"DESKTOP", "user-desktop-symbolic"},
                                        {"DOCUMENTS", "folder-documents-symbolic"},
                                        {"DOWNLOAD", "folder-download-symbolic"},
                                        {"MUSIC", "folder-music-symbolic"},
                                        {"PICTURES", "folder-pictures-symbolic"}}};
  const auto it = std::ranges::find(kIcons, kind, &Kind::name);
  return it == kIcons.end() ? "folder-videos-symbolic" : it->icon;
}

std::string work_text(Work::Kind kind) {
  switch (kind) {
    case Work::Kind::Copy: return _("Copying");
    case Work::Kind::Move: return _("Moving");
    case Work::Kind::Trash: return _("Moving to the trash");
    case Work::Kind::Restore: return _("Putting back");
    case Work::Kind::Delete: return _("Deleting");
  }
  return {};
}

// What went wrong, for people.
std::string error_text(const Work &work, int error) {
  if (error == EINVAL && (work.kind == Work::Kind::Copy || work.kind == Work::Kind::Move))
    return _("a folder can't go into itself");
  if (error == EEXIST) return _("there is something with this name already");
  if (error == ENOENT && work.kind == Work::Kind::Restore) return _("nobody has noted where it was");
  return std::strerror(error);
}

}  // namespace

FilesWindow::FilesWindow(Shared &shared, const Place &place, const fs::path &select)
    : N_Double_Window(kWidth, kHeight),
      shared_(shared),
      jobs_([this](const Work &work, const Outcome &outcome) { finished(work, outcome); }) {
  copy_label(_("Files"));
  xclass("nexo-files");
  for (const auto &[sort, name] : kSorts)
    if (shared_.options.sort == name) sort_ = sort;

  side_ = new nde::SideList(kGap, kGap, kSide, kHeight - 2 * kGap, [this](int index) { go_side(index); });
  back_key_ = add_key("go-previous-symbolic", _("Back"), [this] { step(back_, forward_); });
  forward_key_ = add_key("go-next-symbolic", _("Forward"), [this] { step(forward_, back_); });
  up_key_ = add_key("go-up-symbolic", _("To the folder above"), [this] { go_up(); });
  path_ = new PathBar(0, 0, 10, kKey, [this](const fs::path &path) { go_to(path); });
  filter_ = new N_Search_Input(0, 0, 10, kKey);
  filter_->placeholder(_("Filter"));
  filter_->when(NTK_WHEN_CHANGED);
  filter_->on([this] { show_items(); });
  look_key_ = add_key("view-list-symbolic", _("Icons or a list"), [this] { set_list(!shared_.options.list); });
  menu_key_ = add_key("open-menu-symbolic", _("Menu"), [this] { show_main_menu(); });
  view_ = new FileView(0, 0, 10, 10,
                       {.open = [this] { open_selected(); },
                        .menu = [this](int x, int y) { show_menu(x, y); },
                        .selected = [this] { show_status(); },
                        .sort = [this](Sort by) { sort_by(by); },
                        .rename = [this](const Item &item, const std::string &name) { rename(item, name); },
                        .drop = [this](const std::vector<fs::path> &files, const fs::path &folder) { dropped(files, folder); }},
                       shared_.types);
  view_->set_list(shared_.options.list);
  view_->set_sort(sort_, shared_.options.backwards);
  status_ = new N_Box(0, 0, 10, kStatus);
  status_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  status_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  job_text_ = new N_Box(0, 0, 10, kStatus);
  job_text_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  job_bar_ = new N_Progress(0, 0, 10, 8);
  stop_key_ = new N_Button(0, 0, 90, 30);
  stop_key_->copy_label(_("Stop"));
  stop_key_->on([this] { jobs_.stop(); });
  for (N_Widget *part : std::initializer_list<N_Widget *>{job_text_, job_bar_, stop_key_}) part->hide();
  end();
  resizable(view_);
  size_range(kLeastWidth, kLeastHeight);
  callback([](N_Widget *window, void *) { static_cast<FilesWindow *>(window)->close(); });
  fill_places();
  arrange();
  if (!select.empty()) select_next_ = {select};
  visit(place);
  view_->take_focus();
  Ntk::add_timeout(kLookAgain, on_look, this);
}

FilesWindow::~FilesWindow() {
  Ntk::remove_timeout(on_look, this);
  Ntk::remove_timeout(on_progress, this);
  loading_.cancel();
}

N_Button *FilesWindow::add_key(const char *icon, const char *name, std::function<void()> press) {
  constexpr int kIcon = 18;
  auto *key = new N_Button(0, 0, kKey, kKey);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  key->image(nde::find_icon(icon, kIcon));
  key->deimage(N_Icon::get(icon, kIcon, N_Relief::color(RELIEF_LINE)));  // while there is nothing to go to
  key->copy_tooltip(name);
  key->visible_focus(0);  // the files keep the keyboard
  key->on(std::move(press));
  return key;
}

void FilesWindow::arrange() {
  side_->resize(kGap, kGap, kSide, h() - 2 * kGap);
  const int left = kSide + 2 * kGap, right = w() - kGap;
  int at = left;
  for (N_Button *key : {back_key_, forward_key_, up_key_}) {
    key->resize(at, kGap, kKey, kKey);
    at += kKey + 2;
  }
  menu_key_->resize(right - kKey, kGap, kKey, kKey);
  look_key_->resize(right - 2 * kKey - 2, kGap, kKey, kKey);
  const int filter = std::clamp((right - left) / 4, 110, 220);
  const int filter_at = right - 2 * kKey - 2 - 8 - filter;
  filter_->resize(filter_at, kGap, filter, kKey);
  path_->resize(at + 6, kGap, filter_at - at - 6 - 8, kKey);
  const int top = 2 * kGap + kKey;
  const int bottom = h() - kStatus - 6 - (jobs_shown_ ? kJob : 0);
  view_->resize(left, top, right - left, bottom - top);
  status_->resize(left + 4, h() - kStatus - 4, right - left - 4, kStatus);
  constexpr int kStop = 90;
  job_text_->resize(left + 4, bottom + 2, right - left - kStop - kGap - 4, kStatus);
  job_bar_->resize(left + 4, bottom + 2 + kStatus, right - left - kStop - kGap - 4, 8);
  stop_key_->resize(right - kStop, bottom + 6, kStop, 30);
  redraw();
}

void FilesWindow::resize(int x, int y, int w, int h) {
  const bool other = w != this->w() || h != this->h();
  N_Double_Window::resize(x, y, w, h);
  if (other) arrange();
}

// --- places --------------------------------------------------------------------

void FilesWindow::fill_places() {
  side_->clear_places();
  side_places_.clear();
  const auto add = [this](const std::string &name, std::vector<std::string> icons, SidePlace place) {
    icons.emplace_back("folder-symbolic");
    side_->add_place(name, icons);
    side_places_.push_back(std::move(place));
  };
  side_->add_heading(_("Places"));
  add(_("Home"), {"user-home-symbolic", "go-home-symbolic"}, {{shared_.home}, {}});
  for (const UserFolder &folder : user_folders(nde::config_folders().front() / "user-dirs.dirs", shared_.home))
    add(folder_name(folder.kind), {folder_icon(folder.kind)}, {{folder.path}, {}});
  add(_("Trash"), {"user-trash-symbolic"}, {{{}, true}, {}});
  const auto bookmarks = read_bookmarks(shared_.bookmarks_file);
  if (!bookmarks.empty()) side_->add_heading(_("Bookmarks"));
  for (const auto &[path, name] : bookmarks)
    add(name.empty() ? shown_name(path) : nde::printable(name), {"folder-symbolic"}, {{path}, {}});
  side_->add_heading(_("Devices"));
  add(_("File system"), {"drive-harddisk-symbolic"}, {{"/"}, {}});
  for (const nde::Drive &drive : shared_.drives.all())
    // TRANSLATORS: a disk without a name, such as "Disk, 16.0 GiB"
    add(drive.name.empty() ? nde::format(_("Disk, %s"), nde::size_text(drive.size)) : nde::printable(drive.name),
        {drive.removable ? "drive-removable-media-symbolic" : "drive-harddisk-symbolic"},
        {{drive.place}, drive.place.empty() ? drive.id : std::string()});
  choose_place();
}

void FilesWindow::choose_place() {
  const auto it = std::ranges::find_if(side_places_, [this](const SidePlace &p) { return p.drive.empty() && p.place == place_; });
  side_->choose(it == side_places_.end() ? -1 : static_cast<int>(it - side_places_.begin()));
}

void FilesWindow::places_changed() { fill_places(); }

void FilesWindow::go_side(int index) {
  if (index < 0 || static_cast<std::size_t>(index) >= side_places_.size()) return;
  const SidePlace chosen = side_places_[static_cast<std::size_t>(index)];
  view_->take_focus();
  if (chosen.drive.empty()) return go(chosen.place);
  shared_.drives.mount(chosen.drive, [this, alive = std::weak_ptr<int>(alive_)](const std::string &place) {
    if (alive.expired()) return;
    if (!place.empty()) return go({place, false});
    choose_place();
    n_alert(_("This disk can't be mounted."));
  });
}

void FilesWindow::go(const Place &place) {
  if (place == place_) return load();
  back_.push_back(place_);
  forward_.clear();
  visit(place);
}

void FilesWindow::go_to(const fs::path &typed) {
  std::error_code error;
  fs::path path = (typed.is_absolute() ? typed : place_.folder / typed).lexically_normal();
  if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();
  if (!fs::exists(path, error)) return n_alert(_("There is no %s."), nde::printable(path.string()).c_str());
  view_->take_focus();
  if (fs::is_directory(path, error)) return go({path, false});
  select_next_ = {path};
  go({path.parent_path(), false});
}

void FilesWindow::step(std::vector<Place> &from, std::vector<Place> &to) {
  if (from.empty()) return;
  const Place place = from.back();
  from.pop_back();
  to.push_back(place_);
  if (place_.folder.parent_path() == place.folder) select_next_ = {place_.folder};
  visit(place);
}

void FilesWindow::go_up() {
  if (place_.trash || place_.folder == place_.folder.root_path()) return;
  select_next_ = {place_.folder};  // where one comes from
  go({place_.folder.parent_path(), false});
}

void FilesWindow::visit(const Place &place) {
  place_ = place;
  filter_->value("");
  all_.clear();
  view_->set_trash(place.trash);
  view_->set_nothing("");
  view_->set_items({});
  view_->to_top();
  if (place.trash) path_->show_name(_("Trash"));
  else path_->show_folder(place.folder);
  const auto set = [](N_Button *key, bool on) { on ? key->activate() : key->deactivate(); };
  set(back_key_, !back_.empty());
  set(forward_key_, !forward_.empty());
  set(up_key_, !place.trash && place.folder != place.folder.root_path());
  choose_place();
  load();
}

void FilesWindow::load() {
  loading_.cancel();
  std::error_code error;
  // Before it is read: what changes meanwhile is seen at the next look.
  time_ = fs::last_write_time(place_.trash ? shared_.data_home / "Trash" / "files" : place_.folder, error);
  loading_ = N_Task::run(
      [place = place_, data = shared_.data_home, &types = shared_.types, sort = sort_, backwards = shared_.options.backwards] {
        Listing listing = place.trash ? list_trash(data, types) : list_folder(place.folder, types);
        sort_items(listing.items, sort, backwards);
        return listing;
      },
      [this](Listing listing) {
        all_ = std::move(listing.items);
        error_ = listing.error;
        copy_label((place_.trash ? std::string(_("Trash")) : shown_name(place_.folder)).c_str());  // of what is shown
        show_items();
        if (auto next = std::exchange(select_next_, {}); !next.empty()) view_->select(std::move(next));
        if (const auto name = std::exchange(name_next_, {}); !name.empty()) view_->ask_name(name);
      },
      this);
}

void FilesWindow::show_items() {
  const std::string wanted = nde::plain(filter_->value());
  std::vector<Item> items;
  for (const Item &item : all_) {
    if (item.hidden && !shared_.options.hidden) continue;
    if (!wanted.empty() && nde::plain(item.name).find(wanted) == std::string::npos) continue;
    items.push_back(item);
  }
  if (error_) view_->set_nothing(nde::format(_("This folder can't be read: %s"), std::string(std::strerror(error_))));
  else if (!all_.empty() && !wanted.empty()) view_->set_nothing(_("Nothing has this in its name."));
  else view_->set_nothing(place_.trash ? _("The trash is empty.") : _("This folder is empty."));
  view_->set_items(std::move(items));
  show_status();
}

void FilesWindow::show_status() {
  const std::vector<Item> chosen = view_->selected();
  std::string text = things_text(view_->items().size());
  if (!chosen.empty()) {
    std::uint64_t size = 0;
    for (const Item &item : chosen) size += item.size;
    const auto count = static_cast<int>(chosen.size());
    text = nde::format(ngettext("%d selected", "%d selected", static_cast<unsigned long>(count)), count);
    if (size) text += " (" + nde::size_text(size) + ")";
  }
  std::error_code error;
  const fs::space_info space = fs::space(place_.trash ? shared_.home : place_.folder, error);
  if (!error) text += " · " + nde::format(_("%s free"), nde::size_text(space.available));
  status_->copy_label(text.c_str());
  status_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  redraw();
}

void FilesWindow::look() {
  std::error_code error;
  const auto time = fs::last_write_time(place_.trash ? shared_.data_home / "Trash" / "files" : place_.folder, error);
  if (!error && time != time_) return load();
  // It was removed, or its disk was taken out.
  if (error == std::errc::no_such_file_or_directory && !place_.trash) {
    fs::path up = place_.folder;
    while (up != up.root_path() && !fs::exists(up, error)) up = up.parent_path();
    visit({up, false});
  }
}

void FilesWindow::on_look(void *self) {
  static_cast<FilesWindow *>(self)->look();
  Ntk::repeat_timeout(kLookAgain, on_look, self);
}

// --- files ---------------------------------------------------------------------

void FilesWindow::open_selected() {
  const std::vector<Item> items = view_->selected();
  if (place_.trash) {
    if (!items.empty()) show_properties(items, shared_.types);
    return;
  }
  if (items.size() == 1 && items[0].folder) return go({items[0].path, false});
  constexpr std::size_t kMany = 10;
  if (items.size() > kMany &&
      n_choice("%s", _("Cancel"), _("Open all"), nullptr,
               nde::format(_("Really open %d things at once?"), static_cast<int>(items.size())).c_str()) != 1)
    return;
  const nde::Apps &apps = shared_.fresh_apps();
  for (const Item &item : items) {
    if (item.folder) shared_.open_window({item.path, false});
    else nde::open_file(apps, item.path, item.type);
  }
}

void FilesWindow::open_with(const std::vector<Item> &items, const std::string &id) {
  const nde::Apps &apps = shared_.fresh_apps();
  const nde::App *app = apps.get(id);
  if (!app) return;
  for (const Item &item : items)
    nde::run_app(apps, *app, nde::split_command(app->exec, *app, app->file, item.path.string()));
}

void FilesWindow::add_open_with(nde::Menu &menu, const std::vector<Item> &items) {
  const std::string &type = items[0].type;
  if (std::ranges::any_of(items, [&](const Item &i) { return i.type != type; })) return;
  std::vector<const nde::App *> able;
  for (const auto &[id, app] : shared_.fresh_apps().all())
    if (app.listed && app.for_us && std::ranges::find(app.types, type) != app.types.end()) able.push_back(&app);
  if (able.empty()) return;
  std::ranges::sort(able, [](const nde::App *a, const nde::App *b) { return compare_names(a->name, b->name) < 0; });
  menu.begin(_("Open with"), nullptr);
  for (const nde::App *app : able)
    menu.add(nde::printable(app->name), [this, items, id = app->id] { open_with(items, id); },
             nde::find_icon(app->icon, nde::kMenuIcon));
  menu.end();
}

void FilesWindow::add_view_choices(nde::Menu &menu) {
  menu.begin(_("Order"), nullptr);
  const std::array<std::pair<Sort, std::string>, 4> sorts{
      {{Sort::Name, _("Name")}, {Sort::Size, _("Size")}, {Sort::Type, _("Type")}, {Sort::Time, _("Time")}}};
  for (const auto &[sort, name] : sorts)
    menu.add_check(name, sort_ == sort, [this, sort = sort] {
      if (sort_ != sort) sort_by(sort);
    });
  menu.divider();
  menu.add_check(_("Backwards"), shared_.options.backwards, [this] { sort_by(sort_); });
  menu.end();
  menu.add_check(_("As a list"), shared_.options.list, [this] { set_list(!shared_.options.list); });
  menu.add_check(_("Hidden files"), shared_.options.hidden, [this] { set_hidden(!shared_.options.hidden); });
  menu.show_key(NTK_CTRL | 'h');
}

void FilesWindow::add_folder_choices(nde::Menu &menu) {
  if (place_.trash) {
    menu.add(_("Empty the trash…"), [this] { empty_trash(); });
    if (all_.empty()) menu.disable_last();
    menu.divider();
    return;
  }
  menu.add(_("New folder"), [this] { make_folder(); }, nde::find_icon("folder-new", nde::kMenuIcon));
  menu.show_key(NTK_CTRL | NTK_SHIFT | 'n');
  menu.add(_("Paste"), [this] { paste(); });
  menu.show_key(NTK_CTRL | 'v');
  menu.add(_("Select all"), [this] { view_->select_all(); });
  menu.show_key(NTK_CTRL | 'a');
  menu.divider();
}

void FilesWindow::add_item_choices(nde::Menu &menu, const std::vector<Item> &items) {
  if (place_.trash) {
    menu.add(_("Put back"), [this, items] { work_on(Work::Kind::Restore, items); });
    menu.add(_("Delete forever…"), [this] { delete_selected(); });
    menu.divider();
    menu.add(_("Properties"), [this, items] { show_properties(items, shared_.types); });
    return;
  }
  menu.add(_("Open"), [this] { open_selected(); });
  if (items.size() == 1 && items[0].folder)
    menu.add(_("Open in a new window"), [this, path = items[0].path] { shared_.open_window({path, false}); });
  add_open_with(menu, items);
  menu.divider();
  menu.add(_("Cut"), [this] { copy(true); });
  menu.show_key(NTK_CTRL | 'x');
  menu.add(_("Copy"), [this] { copy(false); });
  menu.show_key(NTK_CTRL | 'c');
  menu.divider();
  if (items.size() == 1) {
    menu.add(_("Rename…"), [this] { rename_selected(); });
    menu.show_key(NTK_F + 2);
  }
  menu.add(_("Move to the trash"), [this] { trash_selected(); });
  menu.show_key(NTK_Delete);
  menu.add(_("Delete forever…"), [this] { delete_selected(); });
  menu.show_key(NTK_SHIFT | NTK_Delete);
  menu.divider();
  menu.add(_("Properties"), [this, items] { show_properties(items, shared_.types); });
  menu.show_key(NTK_ALT | NTK_Enter);
}

void FilesWindow::show_menu(int x, int y) {
  nde::Menu menu;
  const std::vector<Item> items = view_->selected();
  if (!items.empty()) {
    add_item_choices(menu, items);
  } else {
    add_folder_choices(menu);
    add_view_choices(menu);
    if (!place_.trash) {
      menu.divider();
      menu.add(_("Open a terminal here"), [this] { open_terminal(); });
    }
  }
  menu.show_at(x, y, 0, 0);
}

void FilesWindow::show_main_menu() {
  nde::Menu menu;
  menu.add(_("New window"), [this] { shared_.open_window(place_); });
  menu.show_key(NTK_CTRL | 'n');
  add_folder_choices(menu);
  add_view_choices(menu);
  menu.divider();
  if (!place_.trash) {
    menu.add_check(_("Bookmark"), is_bookmark(), [this] { set_bookmark(!is_bookmark()); });
    menu.show_key(NTK_CTRL | 'd');
    menu.add(_("Open a terminal here"), [this] { open_terminal(); });
    for (const nde::Drive &drive : shared_.drives.all()) {
      const fs::path root = drive.place;
      if (root.empty() || root == "/" || std::ranges::mismatch(root, place_.folder).in1 != root.end()) continue;
      menu.add(_("Unmount this disk"), [this, id = drive.id] {
        const Place before = place_;
        visit({shared_.home, false});  // we must not be in its way
        shared_.drives.unmount(id, [this, before, alive = std::weak_ptr<int>(alive_)](bool worked) {
          if (alive.expired()) return;
          if (worked) return n_message(_("The disk can be taken out now."));
          visit(before);
          n_alert(_("The disk can't be unmounted. Is a program still using it?"));
        });
      });
      break;
    }
  }
  menu.show_at(*menu_key_);
}

void FilesWindow::sort_by(Sort by) {
  shared_.options.backwards = by == sort_ && !shared_.options.backwards;
  sort_ = by;
  for (const auto &[sort, name] : kSorts)
    if (sort == by) shared_.options.sort = name;
  shared_.save_options();
  sort_items(all_, sort_, shared_.options.backwards);
  view_->set_sort(sort_, shared_.options.backwards);
  show_items();
}

void FilesWindow::set_list(bool on) {
  shared_.options.list = on;
  shared_.save_options();
  view_->set_list(on);
}

void FilesWindow::set_hidden(bool on) {
  shared_.options.hidden = on;
  shared_.save_options();
  show_items();
}

void FilesWindow::copy(bool cut) {
  const std::vector<Item> items = view_->selected();
  if (!items.empty() && !place_.trash) shared_.clipboard.put(paths_of(items), cut);
}

void FilesWindow::paste() {
  if (place_.trash) return;
  shared_.clipboard.take([this, alive = std::weak_ptr<int>(alive_), folder = place_.folder](
                             const FileClipboard::Files &files, bool cut) {
    if (alive.expired() || files.empty()) return;
    transfer(cut ? Work::Kind::Move : Work::Kind::Copy, files, folder);
    if (cut) shared_.clipboard.clear();
  });
}

void FilesWindow::transfer(Work::Kind kind, std::vector<fs::path> files, const fs::path &folder) {
  Work work{kind, std::move(files), folder, Clash::Skip, shared_.data_home};
  const auto same = clashes(work);
  if (!same.empty()) {
    const auto count = static_cast<int>(same.size());
    const std::string question =
        count == 1 ? nde::format(_("There is something named %s already."), shown_name(same[0]))
                   : nde::format(ngettext("%d thing with such a name is there already.",
                                          "%d things with such names are there already.",
                                          static_cast<unsigned long>(count)), count);
    // Escape is the first answer.
    switch (n_choice("%s\n%s", _("Skip"), _("Keep both"), _("Replace"), question.c_str(),
                     _("What is replaced goes to the trash."))) {
      case 1: work.clash = Clash::KeepBoth; break;
      case 2: work.clash = Clash::Replace; break;
      default: break;
    }
  }
  jobs_.add(std::move(work));
  Ntk::remove_timeout(on_progress, this);
  Ntk::add_timeout(kProgressAgain, on_progress, this);
}

void FilesWindow::dropped(const std::vector<fs::path> &files, const fs::path &folder) {
  if (place_.trash) return jobs_.add({Work::Kind::Trash, files, {}, Clash::Skip, shared_.data_home});
  const fs::path to = folder.empty() ? place_.folder : folder;
  if (std::ranges::all_of(files, [&to](const fs::path &f) { return f.parent_path() == to || f == to; })) return;
  nde::Menu menu;
  menu.add(_("Move here"), [&] { transfer(Work::Kind::Move, files, to); });
  menu.add(_("Copy here"), [&] { transfer(Work::Kind::Copy, files, to); });
  menu.divider();
  menu.add(_("Cancel"), [] {});
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
}

void FilesWindow::make_folder() {
  if (place_.trash) return;
  std::string name = _("New folder");
  if (const int error = nde::make_folder(place_.folder, name))
    return n_alert(_("That didn't work with %s: %s"), name.c_str(), std::strerror(error));
  name_next_ = place_.folder / name;
  load();
}

void FilesWindow::rename_selected() {
  const std::vector<Item> items = view_->selected();
  if (items.size() == 1 && !place_.trash) view_->ask_name(items[0].path);
}

void FilesWindow::rename(const Item &item, const std::string &name) {
  const int error = nde::rename_file(item.path, name);
  const std::string shown = nde::printable(name);
  if (error == 0) select_next_ = {item.path.parent_path() / name};
  load();
  if (error == EINVAL) n_alert(_("%s can't be the name of a file."), shown.c_str());
  else if (error == EEXIST) n_alert(_("There is something named %s already."), shown.c_str());
  else if (error) n_alert(_("That didn't work with %s: %s"), shown.c_str(), std::strerror(error));
}

void FilesWindow::work_on(Work::Kind kind, const std::vector<Item> &items) {
  if (items.empty()) return;
  jobs_.add({kind, paths_of(items), {}, Clash::Skip, shared_.data_home});
  Ntk::remove_timeout(on_progress, this);
  Ntk::add_timeout(kProgressAgain, on_progress, this);
}

void FilesWindow::trash_selected() {
  if (place_.trash) return delete_selected();
  work_on(Work::Kind::Trash, view_->selected());
}

void FilesWindow::delete_selected() {
  const std::vector<Item> items = view_->selected();
  if (items.empty()) return;
  const auto count = static_cast<int>(items.size());
  const std::string question =
      count == 1 ? nde::format(_("Delete %s forever?"), nde::printable(items[0].name))
                 : nde::format(ngettext("Delete %d thing forever?", "Delete %d things forever?",
                                        static_cast<unsigned long>(count)), count);
  if (n_choice("%s", _("Cancel"), _("Delete"), nullptr, question.c_str()) == 1) work_on(Work::Kind::Delete, items);
}

void FilesWindow::empty_trash() {
  if (all_.empty() || !place_.trash) return;
  const std::vector<Item> items = all_;  // what the user has seen, not what comes meanwhile
  if (n_choice("%s", _("Cancel"), _("Empty"), nullptr, _("Delete all that is in the trash forever?")) == 1)
    work_on(Work::Kind::Delete, items);
}

void FilesWindow::finished(const Work &work, const Outcome &outcome) {
  on_progress(this);
  if (work.kind == Work::Kind::Copy || work.kind == Work::Kind::Move)
    for (const fs::path &file : outcome.made)
      if (file.parent_path() == place_.folder) select_next_.insert(file);
  load();
  report(work, outcome);
}

void FilesWindow::report(const Work &work, const Outcome &outcome) {
  std::vector<fs::path> elsewhere;
  std::string text;
  std::size_t lines = 0;
  constexpr std::size_t kMostLines = 6;
  for (const auto &[file, error] : outcome.failed) {
    if (work.kind == Work::Kind::Trash && error == EXDEV) {
      elsewhere.push_back(file);
      continue;
    }
    if (++lines <= kMostLines) text += "\n" + shown_name(file) + ": " + error_text(work, error);
  }
  if (lines > kMostLines) text += "\n…";
  if (lines > 0) n_alert("%s%s", _("Not everything worked:"), text.c_str());
  if (elsewhere.empty()) return;
  const auto count = static_cast<int>(elsewhere.size());
  const std::string question =
      nde::format(ngettext("%d thing is on another disk and can't go to the trash. Delete it forever?",
                           "%d things are on another disk and can't go to the trash. Delete them forever?",
                           static_cast<unsigned long>(count)), count);
  if (n_choice("%s", _("Cancel"), _("Delete"), nullptr, question.c_str()) == 1)
    jobs_.add({Work::Kind::Delete, elsewhere, {}, Clash::Skip, shared_.data_home});
}

void FilesWindow::on_progress(void *data) {
  auto *self = static_cast<FilesWindow *>(data);
  Ntk::remove_timeout(on_progress, data);
  const bool busy = self->jobs_.busy();
  if (busy != self->jobs_shown_) {
    self->jobs_shown_ = busy;
    for (N_Widget *part : std::initializer_list<N_Widget *>{self->job_text_, self->job_bar_, self->stop_key_})
      busy ? part->show() : part->hide();
    self->arrange();
  }
  if (!busy) return;
  const Progress &progress = self->jobs_.progress();
  const std::uint64_t all = progress.all, done = progress.done;
  std::string text = work_text(self->jobs_.work().kind) + ": " + nde::printable(progress.name());
  if (all > 1) text += " (" + nde::size_text(done) + " / " + nde::size_text(all) + ")";
  self->job_text_->copy_label(text.c_str());
  self->job_bar_->indeterminate(all == 0);
  if (all > 0) self->job_bar_->value(static_cast<float>(std::min(100.0 * static_cast<double>(done) / static_cast<double>(all), 100.0)));
  Ntk::add_timeout(kProgressAgain, on_progress, data);
}

void FilesWindow::open_terminal() {
  const nde::App *terminal = nde::terminal_app(shared_.fresh_apps());
  if (!terminal) return n_alert(_("There is no terminal."));
  if (const int error = nde::launch(terminal->command, place_.folder.string()))
    n_alert(_("That didn't work with %s: %s"), nde::printable(terminal->name).c_str(), std::strerror(error));
}

bool FilesWindow::is_bookmark() const {
  return std::ranges::any_of(read_bookmarks(shared_.bookmarks_file), [this](const auto &b) { return b.first == place_.folder; });
}

void FilesWindow::set_bookmark(bool on) {
  if (place_.trash) return;
  std::string text;
  std::ifstream in(shared_.bookmarks_file);
  for (std::string line; std::getline(in, line);) {  // those of other kinds stay
    const auto files = nde::files_from_addresses(line.substr(0, line.find(' ')));
    if (files.empty() || files[0] != place_.folder) text += line + "\n";
  }
  if (on) text += nde::file_address(place_.folder) + "\n";
  if (!nde::write_file(shared_.bookmarks_file, text)) n_alert(_("The bookmark can't be saved."));
  fill_places();
}

void FilesWindow::close() {
  if (jobs_.busy() && n_choice("%s", _("Go on"), _("Stop and close"), nullptr,
                               _("This window is still working on files. Stop that?")) != 1)
    return;
  shared_.close_window(this);
}

// --- the keyboard --------------------------------------------------------------

bool FilesWindow::shortcut() {
  const int key = Ntk::event_key();
  const bool control = Ntk::event_ctrl() != 0, shift = Ntk::event_shift() != 0, alt = Ntk::event_alt() != 0;
  if (alt && !control) {
    switch (key) {
      case NTK_Left: step(back_, forward_); return true;
      case NTK_Right: step(forward_, back_); return true;
      case NTK_Up: go_up(); return true;
      case NTK_Home: go({shared_.home, false}); return true;
      case NTK_Enter: case NTK_KP_Enter: show_properties(view_->selected(), shared_.types); return true;
      default: return false;
    }
  }
  // What is meant for a text must never be done to the files.
  const bool typing = dynamic_cast<N_Input *>(Ntk::focus()) != nullptr;
  constexpr std::array<int, 6> kForText{'c', 'x', 'v', 'a', NTK_Delete, NTK_BackSpace};
  if (typing && std::ranges::find(kForText, key) != kForText.end()) return false;
  if (control) {
    switch (key) {
      case 'c': copy(false); return true;
      case 'x': copy(true); return true;
      case 'v': paste(); return true;
      case 'a': view_->select_all(); return true;
      case 'h': set_hidden(!shared_.options.hidden); return true;
      case 'l': path_->edit(); return true;
      case 'f': filter_->take_focus(); return true;
      case 'd': if (!place_.trash) set_bookmark(!is_bookmark()); return true;
      case 'n': shift ? make_folder() : shared_.open_window(place_); return true;
      case 'w': close(); return true;
      case '1': set_list(false); return true;
      case '2': set_list(true); return true;
      default: return false;
    }
  }
  switch (key) {
    case NTK_BackSpace: go_up(); return true;
    case NTK_Delete: shift ? delete_selected() : trash_selected(); return true;
    case NTK_F + 2: rename_selected(); return true;
    case NTK_F + 5: load(); return true;
    case NTK_Escape:
      if (filter_->size() > 0) {
        filter_->value("");
        show_items();
      }
      path_->stop_editing();
      view_->take_focus();
      return true;  // it doesn't close the window
    default: return false;
  }
}

int FilesWindow::handle(int event) {
  if (event == NTK_PUSH && (Ntk::event_button() == NTK_BACK_MOUSE || Ntk::event_button() == NTK_FORWARD_MOUSE)) {
    if (Ntk::event_button() == NTK_BACK_MOUSE) step(back_, forward_);
    else step(forward_, back_);
    return 1;
  }
  // A group would take Enter for itself, to go to its next part.
  const bool enter = Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter;
  if (event == NTK_SHORTCUT && enter) return shortcut() ? 1 : 0;
  if (N_Double_Window::handle(event)) return 1;
  return event == NTK_SHORTCUT && shortcut() ? 1 : 0;
}

}  // namespace nexo
