// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Input.H>
#include <NTK/N_Progress.H>
#include <NTK/N_RGB_Image.H>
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

#include "choose_bar.hpp"
#include "discovery.hpp"
#include "file_work.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "lines.hpp"
#include "menus.hpp"
#include "network_dialogs.hpp"
#include "drive_info.hpp"
#include "open_drive.hpp"
#include "path_bar.hpp"
#include "places.hpp"
#include "side_list.hpp"
#include "system_info.hpp"
#include "tabs.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 980, kHeight = 640, kLeastWidth = 620, kLeastHeight = 360;
constexpr int kGap = 12, kKey = 36, kSide = 210, kStatus = 24, kJob = 40, kTabs = 40;
// Every system has another way to follow a folder; a look at its time costs nothing.
constexpr double kLookAgain = 1;
constexpr double kFindAfter = 0.3;  // so that it isn't done for each letter

constexpr const char *kWholeNetwork = "network:///";
constexpr std::string_view kDisk = "disk:";  // before the object of a disk, in the address of an item

// gvfs calls its folders "smb-share:server=nas,share=music".
std::string title_of(const fs::path &folder) {
  return folder.parent_path() == mounts_folder() ? nde::printable(name_of_mount(folder.filename().string())) : shown_name(folder);
}

// A drive that isn't mounted has no folder yet.
bool takes_files(const Place &place) { return place.trash || (place.is_folder() && !place.folder.empty()); }

// Unless it is there already, by the name gvfs has for it.
void add_computer(std::vector<Item> &items, const Item &computer) {
  const std::string name = nde::plain(computer.name);
  if (std::ranges::none_of(items, [&](const Item &item) { return item.address == computer.address || nde::plain(item.name) == name; }))
    items.push_back(computer);
}

}  // namespace

FilesWindow::FilesWindow(Shared &shared, const Place &place, const fs::path &select)
    : N_Double_Window(kWidth, kHeight),
      shared_(shared),
      jobs_([this](const Work &work, const Outcome &outcome) { finished(work, outcome); }) {
  copy_label(_("Files"));
  xclass("nexo-files");
  side_ = new nde::SideList(kGap, kGap, kSide, kHeight - 2 * kGap, [this](int index) { go_side(index); });
  side_->on_menu([this](int index, int x, int y) { side_menu(index, x, y); });
  side_->on_drop({.takes = [this](int i) {
                    const SidePlace &on = side_places_.at(static_cast<std::size_t>(i));
                    return on.kind != SidePlace::Kind::AddNetwork && takes_files(on.place);
                  },
                  .drop = [this](int i, const std::vector<fs::path> &files) {
                    dropped(files, side_places_.at(static_cast<std::size_t>(i)).place);
                  }});
  back_key_ = add_key("go-previous-symbolic", _("Back"), [this] { step(&Pane::back, &Pane::forward); });
  forward_key_ = add_key("go-next-symbolic", _("Forward"), [this] { step(&Pane::forward, &Pane::back); });
  up_key_ = add_key("go-up-symbolic", _("To the folder above"), [this] { go_up(); });
  path_ = new PathBar(0, 0, 10, kKey, [this](const fs::path &path) {
    if (!accept_typed(path)) go_to(path);
  });
  path_->on_drop([this](const fs::path &folder, const std::vector<fs::path> &files) { dropped(files, {folder}); });
  filter_ = new N_Search_Input(0, 0, 10, kKey);
  filter_->placeholder(_("Filter"));
  filter_->when(NTK_WHEN_CHANGED);
  filter_->on([this] { filter_changed(); });
  look_key_ = add_key("view-list-symbolic", _("Icons or a list"), [this] {
    Look now = shared_.look_of(here().place);
    now.layout = now.layout == Layout::List ? Layout::Icons : Layout::List;
    set_look(now);
  });
  menu_key_ = add_key("open-menu-symbolic", _("Menu"), [this] { show_main_menu(); });
  tab_row_ = new nde::Tabs(0, 0, 10, kTabs,
                           {.choose = [this](int i) { choose_tab(static_cast<std::size_t>(i)); },
                            .close = [this](int i) { close_tab(static_cast<std::size_t>(i)); },
                            .move = [this](int from, int to) {
                              std::swap(tabs_.at(static_cast<std::size_t>(from)), tabs_.at(static_cast<std::size_t>(to)));
                              tab_ = static_cast<std::size_t>(to);
                              show_tabs();
                            },
                            .add = [this] { open_tab(here().place); },
                            .middle_closes = [] { return true; }});
  tab_row_->on_drop({.takes = [this](int i) { return takes_files(tabs_.at(static_cast<std::size_t>(i))->here().place); },
                     .drop = [this](int i, const std::vector<fs::path> &files) {
                       dropped(files, tabs_.at(static_cast<std::size_t>(i))->here().place);
                     }});
  tab_row_->hide();
  tabs_.push_back(std::make_unique<Tab>());
  tabs_[0]->panes.push_back(make_pane());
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
  if (shared_.question) make_choose_bar();
  end();
  resizable(nullptr);
  size_range(kLeastWidth, kLeastHeight);
  nde::fit_to_screen(*this);
  callback([](N_Widget *window, void *) { static_cast<FilesWindow *>(window)->close(); });
  here().place = place;
  fill_places();
  arrange();
  if (!select.empty()) here().select_next = {select};
  visit(here(), place);
  if (bar_ && shared_.question->kind == nde::FileQuestion::Kind::Save) bar_->edit_name();
  else here().view->take_focus();
  tell_title();
  Ntk::add_timeout(kLookAgain, on_look, this);
}

FilesWindow::~FilesWindow() {
  Ntk::remove_timeout(on_look, this);
  Ntk::remove_timeout(on_dropped, this);
  Ntk::remove_timeout(on_find, this);
  Ntk::remove_timeout(on_progress, this);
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
  const bool side = shared_.options.side_pane;
  if (side) side_->show();
  else side_->hide();
  side_->resize(kGap, kGap, kSide, h() - 2 * kGap);
  const int left = side ? kSide + 2 * kGap : kGap, right = w() - kGap;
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
  int top = 2 * kGap + kKey;
  if (tabs_.size() > 1) {
    tab_row_->resize(left, top - kGap / 2, right - left, kTabs);
    tab_row_->show();
    top += kTabs - kGap / 2;
  } else {
    tab_row_->hide();
  }
  const int foot = h() - (bar_ ? bar_->height() : 0), bottom = foot - kStatus - 6 - (jobs_shown_ ? kJob : 0);
  if (bar_) bar_->resize(left, foot, right - left, bar_->height());
  const auto count = static_cast<int>(tab().panes.size()), wide = (right - left - (count - 1) * kGap) / count;
  for (int i = 0; i < count; ++i)
    tab().panes[static_cast<std::size_t>(i)]->view->resize(left + i * (wide + kGap), top, wide, bottom - top);
  status_->resize(left + 4, foot - kStatus - 4, right - left - 4, kStatus);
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

// --- tabs ----------------------------------------------------------------------

std::unique_ptr<Pane> FilesWindow::make_pane() {
  auto pane = std::make_unique<Pane>();
  Pane *p = pane.get();
  N_Group *const before = N_Group::current();  // the constructor goes on adding parts
  begin();
  pane->view = new FileView(0, 0, 10, 10,
                            {.used = [this, p] { use(*p); },
                             .open = [this] { open_selected(); },
                             .open_aside = [this](const Item &item) { open_aside(item); },
                             .menu = [this](int x, int y) { show_menu(x, y); },
                             .selected = [this] { take_name(); show_status(); },
                             .sort = [this](Sort by) { sort_by(by); },
                             .rename = [this](const Item &item, const std::string &name) { rename(item, name); },
                             .drop = [this, p](const std::vector<fs::path> &files, const fs::path &folder) {
                               use(*p);
                               dropped(files, folder.empty() ? here().place : Place{folder});
                             }},
                            shared_.types, shared_.options);
  pane->view->pass_escape(shared_.question.has_value());
  N_Group::current(before);
  return pane;
}

void FilesWindow::use(const Pane &pane) {
  shared_.used(this);
  if (tabs_.empty() || &pane == &here()) return;
  const auto it = std::ranges::find(tab().panes, &pane, &std::unique_ptr<Pane>::get);
  if (it == tab().panes.end()) return;
  tab().at = static_cast<std::size_t>(it - tab().panes.begin());
  show_here();
}

void FilesWindow::show_here() {
  const Pane &pane = here();
  const Place &place = pane.place;
  filter_->value(pane.filter.c_str());
  if (place.trash) path_->show_name(_("Trash"));
  else if (place.computer) path_->show_name(_("Computer"));
  else if (place.network == kWholeNetwork) path_->show_name(_("Network"));
  else if (!place.network.empty()) path_->show_name(place.network);
  else path_->show_folder(place.folder);
  const auto set = [](N_Button *key, bool on) { on ? key->activate() : key->deactivate(); };
  set(back_key_, !pane.back.empty());
  set(forward_key_, !pane.forward.empty());
  set(up_key_, can_go_up());
  look_key_->image(nde::find_icon(shared_.look_of(place).layout == Layout::List ? "view-grid-symbolic" : "view-list-symbolic", 18));
  for (const auto &one : tab().panes) one->view->mark(tab().panes.size() > 1 && one.get() == &pane);
  choose_place();
  show_tabs();
  show_status();
}

void FilesWindow::tell_title() {
  const std::string asked = shared_.question ? nde::printable(shared_.question->title) : std::string();
  copy_label(asked.empty() ? title_of_tab(here().place).c_str() : asked.c_str());
}

void FilesWindow::open_elsewhere(const Place &place) { shared_.question ? open_tab(place) : shared_.open_window(place); }

std::string FilesWindow::title_of_tab(const Place &place) const {
  if (place.trash) return _("Trash");
  if (place.computer) return _("Computer");
  if (place.network == kWholeNetwork) return _("Network");
  if (!place.network.empty()) return nde::printable(name_of_address(place.network));
  return shared_.options.full_paths ? nde::printable(place.folder.string()) : title_of(place.folder);
}

void FilesWindow::show_tabs() {
  std::vector<nde::Tabs::Tab> row;
  for (const auto &one : tabs_) row.push_back({title_of_tab(one->here().place)});
  tab_row_->show_tabs(std::move(row), static_cast<int>(tab_));
  if (shared_.options.keep_tabs && !shared_.question) shared_.keep_tabs(places(), tab_);
}

std::vector<Place> FilesWindow::places() const {
  std::vector<Place> out;
  for (const auto &one : tabs_) out.push_back(one->here().place);
  return out;
}

void FilesWindow::each_pane(const std::function<void(Pane &)> &call) const {
  for (const auto &one : tabs_)
    for (const auto &pane : one->panes) call(*pane);
}

bool FilesWindow::is_shown(const Pane &pane) const {
  return std::ranges::any_of(tab().panes, [&pane](const auto &p) { return p.get() == &pane; });
}

void FilesWindow::open_tab(const Place &place) {
  auto added = std::make_unique<Tab>();
  added->panes.push_back(make_pane());
  tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(tab_) + 1, std::move(added));
  choose_tab(tab_ + 1);
  visit(here(), place);
}

void FilesWindow::choose_tab(std::size_t index) {
  if (index >= tabs_.size()) return;
  path_->stop_editing();
  tab_ = index;
  for (const auto &one : tabs_)
    for (const auto &pane : one->panes) one == tabs_[tab_] ? pane->view->show() : pane->view->hide();
  arrange();
  here().view->take_focus();
  show_here();
  tell_title();
  if (!here().place.folder.empty() || here().place.trash) look();  // what has changed meanwhile
}

void FilesWindow::step_tab(int by) {
  const auto count = static_cast<int>(tabs_.size());
  choose_tab(static_cast<std::size_t>((static_cast<int>(tab_) + by + count) % count));
}

void FilesWindow::remove_pane(std::unique_ptr<Pane> pane) {
  pane->loading.cancel();
  pane->stop_finding();
  pane->listing = nullptr;
  pane->view->hide();
  remove(pane->view);
  Ntk::delete_widget(pane->view);
  gone_.push_back(std::move(pane));
  Ntk::add_timeout(0, [](void *self) { static_cast<FilesWindow *>(self)->gone_.clear(); }, this);
}

void FilesWindow::close_tab(std::size_t index) {
  if (index >= tabs_.size()) return;
  if (tabs_.size() == 1) return close();
  const std::unique_ptr<Tab> old = std::move(tabs_[index]);
  constexpr std::size_t kMostClosed = 20;
  closed_tabs_.push_back(old->here().place);
  if (closed_tabs_.size() > kMostClosed) closed_tabs_.erase(closed_tabs_.begin());
  tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(index));
  if (tab_ > index || tab_ == tabs_.size()) --tab_;
  for (auto &pane : old->panes) remove_pane(std::move(pane));
  choose_tab(tab_);
}

void FilesWindow::reopen_tab() {
  if (closed_tabs_.empty()) return;
  const Place place = closed_tabs_.back();
  closed_tabs_.pop_back();
  open_tab(place);
}

void FilesWindow::split() {
  if (tab().panes.size() > 1) {
    std::unique_ptr<Pane> other = std::move(tab().panes[1 - tab().at]);
    tab().panes.erase(tab().panes.begin() + static_cast<std::ptrdiff_t>(1 - tab().at));
    tab().at = 0;
    remove_pane(std::move(other));
    arrange();
    return show_here();
  }
  const Place place = here().place;
  tab().panes.push_back(make_pane());
  tab().at = 1;
  arrange();
  visit(here(), place);
  here().view->take_focus();
}

void FilesWindow::other_side() {
  if (tab().panes.size() < 2) return;
  tab().panes[1 - tab().at]->view->take_focus();  // which tells us
}

// --- how it looks

void FilesWindow::set_look(const Look &look) { shared_.set_look(here().place, look); }

void FilesWindow::zoom(int by) {
  Look now = shared_.look_of(here().place);
  now.zoom = by == 0 ? Look().zoom : std::clamp(now.zoom + by, 0, static_cast<int>(kIconSizes.size()) - 1);
  set_look(now);
}

void FilesWindow::options_changed() {
  each_pane([this](Pane &pane) {
    const Look look = shared_.look_of(pane.place);
    pane.view->set_look(look);
    pane.view->options_changed();
    sort_items(pane.all, look.sort, look.backwards, shared_.options.folders_first);
    show_items(pane);
  });
  fill_places();
  arrange();
  show_here();
  tell_title();
}

// --- places --------------------------------------------------------------------

void FilesWindow::fill_places() {
  side_->clear_places();
  side_->icon_size(shared_.options.side_icon);
  side_places_.clear();
  const auto add = [this](const std::string &name, std::vector<std::string> icons, SidePlace place) {
    icons.emplace_back("folder-symbolic");
    if (!shared_.options.side_symbols) {  // the same names without the ending are the colourful ones
      std::vector<std::string> colourful;
      for (const std::string &icon : icons) colourful.push_back(icon.substr(0, icon.rfind("-symbolic")));
      icons.insert(icons.begin(), colourful.begin(), colourful.end());
    }
    side_->add_place(name, icons);
    side_places_.push_back(std::move(place));
  };
  side_->add_heading(_("Places"));
  add(_("Computer"), {"computer-symbolic"}, {{{}, false, {}, true}});
  add(_("Home"), {"user-home-symbolic", "go-home-symbolic"}, {{shared_.home}});
  for (const UserFolder &folder : user_folders(nde::config_folders().front() / "user-dirs.dirs", shared_.home))
    add(folder_name(folder.kind), {folder_icon(folder.kind)}, {{folder.path}});
  if (!shared_.question) add(_("Trash"), {"user-trash-symbolic"}, {{{}, true}});
  const auto bookmarks = read_bookmarks(shared_.bookmarks_file);
  if (!bookmarks.empty()) side_->add_heading(_("Bookmarks"));
  for (const auto &[path, name] : bookmarks)
    add(name.empty() ? shown_name(path) : nde::printable(name), {"folder-symbolic"}, {{path}, {}, {}, SidePlace::Kind::Bookmark});
  side_->add_heading(_("Devices"));
  add(_("File system"), {"drive-harddisk-symbolic"}, {{"/"}});
  for (const nde::Drive &drive : shared_.drives.all())
    add(nde::drive_name(drive),
        {drive.folder ? drive.encrypted ? "folder-locked-symbolic" : "folder-remote-symbolic" : drive.removable ? "drive-removable-media-symbolic" : "drive-harddisk-symbolic"},
        {{drive.place}, drive.id, {}, SidePlace::Kind::Drive});
  if (has_network()) {
    side_->add_heading(_("Network"));
    add(_("Whole network"), {"network-workgroup-symbolic"}, {{{}, false, kWholeNetwork}});
    std::vector<fs::path> connected = connected_drives();
    for (const NetworkDrive &drive : shared_.network_drives) {
      SidePlace place{{}, {}, drive.address, SidePlace::Kind::Network};
      const auto it = std::ranges::find_if(connected, [&drive](const fs::path &folder) {
        return is_mount_of(folder.filename().string(), drive.address);
      });
      if (it != connected.end()) {
        place.place.folder = *it;
        connected.erase(it);
      }
      add(nde::printable(drive.name), {"folder-remote-symbolic", "network-server-symbolic"}, std::move(place));
    }
    for (const fs::path &folder : connected)  // by other programs, or without keeping them
      add(nde::printable(name_of_mount(folder.filename().string())), {"folder-remote-symbolic", "network-server-symbolic"},
          {{folder}, {}, {}, SidePlace::Kind::Network});
    add(_("Add a network drive…"), {"list-add-symbolic"}, {{}, {}, {}, SidePlace::Kind::AddNetwork});
  }
  choose_place();
}

void FilesWindow::choose_place() {
  const auto shows = [this](const SidePlace &p) {
    return p.kind != SidePlace::Kind::AddNetwork && (!p.place.is_folder() || !p.place.folder.empty()) && p.place == here().place;
  };
  // A folder may be there twice, as a place and a bookmark: the one that was pressed stays.
  const int now = side_->current();
  if (now >= 0 && static_cast<std::size_t>(now) < side_places_.size() && shows(side_places_[static_cast<std::size_t>(now)])) return side_->choose(now);
  const auto it = std::ranges::find_if(side_places_, shows);
  side_->choose(it == side_places_.end() ? -1 : static_cast<int>(it - side_places_.begin()));
}

void FilesWindow::places_changed() {
  fill_places();
  each_pane([this](Pane &pane) {
    if (pane.place.computer) load(pane);
  });
}

void FilesWindow::go_side(int index) {
  if (index < 0 || static_cast<std::size_t>(index) >= side_places_.size()) return;
  const SidePlace chosen = side_places_[static_cast<std::size_t>(index)];
  here().view->take_focus();
  if (chosen.kind == SidePlace::Kind::AddNetwork) {
    choose_place();
    return add_network_drive();
  }
  if (!chosen.place.is_folder() || !chosen.place.folder.empty()) {
    // The drive itself says which folder of it to begin with.
    if (chosen.address.empty()) return go(chosen.place);
  }
  if (!chosen.address.empty()) {
    choose_place();
    return open_address(chosen.address, name_of_side(chosen.address));
  }
  open_disk(chosen.drive);
}

void FilesWindow::open_disk(const std::string &id) {
  const auto all = shared_.drives.all();
  const auto it = std::ranges::find(all, id, &nde::Drive::id);
  if (it == all.end()) return choose_place();  // it has just been taken out
  nde::open_drive(shared_.drives, *it, "nexo-files", [this, alive = std::weak_ptr<int>(alive_)](const std::string &place) {
    if (alive.expired()) return;
    if (!place.empty()) return go({place});
    choose_place();
  });
}

std::string FilesWindow::name_of_side(const std::string &address) const {
  const auto it = std::ranges::find(shared_.network_drives, address, &NetworkDrive::address);
  return it == shared_.network_drives.end() ? name_of_address(address) : it->name;
}

void FilesWindow::side_menu(int index, int x, int y) {
  const SidePlace chosen = side_places_[static_cast<std::size_t>(index)];
  if (chosen.kind == SidePlace::Kind::AddNetwork) return;
  nde::Menu menu;
  menu.add(_("Open"), "document-open-symbolic", [this, index] { go_side(index); });
  const bool there = !chosen.place.is_folder() || !chosen.place.folder.empty();
  if (there) menu.add(_("Open in a new tab"), "tab-new-symbolic", [this, place = chosen.place] { open_tab(place); });
  if (there && !shared_.question) menu.add(_("Open in a new window"), "window-new-symbolic", [this, place = chosen.place] { shared_.open_window(place); });
  const fs::path folder = chosen.place.folder;
  if (!folder.empty()) menu.add(_("Open a terminal here"), "utilities-terminal-symbolic", [this, folder] { open_terminal(folder); });
  menu.divider();
  if (chosen.place.trash) menu.add(_("Empty the trash…"), "user-trash-full-symbolic", [this] { empty_trash(); });
  if (chosen.kind == SidePlace::Kind::Bookmark)
    menu.add(_("Remove from this list"), "list-remove-symbolic", [this, folder] { set_bookmark(folder, false); });
  if (chosen.kind == SidePlace::Kind::Drive && there && folder != "/")
    menu.add(_("Unmount this disk"), "media-eject-symbolic", [this, id = chosen.drive, folder] { unmount(id, folder); });
  if (chosen.kind == SidePlace::Kind::Drive || folder == "/")
    menu.add(_("Information"), "dialog-information-symbolic", [this, id = chosen.drive, folder] {
      nde::show_drive_info(shared_.drives, id, folder.string(), "nexo-files");
    });
  else if (!folder.empty() && !is_remote(folder))
    menu.add(_("Properties"), "document-properties-symbolic", [this, folder] { show_folder(folder); });
  if (chosen.kind == SidePlace::Kind::Network && there)
    menu.add(_("Disconnect"), "network-offline-symbolic", [this, folder] { disconnect_drive(folder); });
  if (!chosen.address.empty())
    menu.add(_("Remove from this list"), "list-remove-symbolic", [this, address = chosen.address] {
      std::erase_if(shared_.network_drives, [&address](const NetworkDrive &d) { return d.address == address; });
      if (!shared_.save_network_drives()) n_alert(_("The network drives can't be saved."));
    });
  menu.show_at(x, y, 0, 0);
}

// --- the network ---------------------------------------------------------------

void FilesWindow::open_address(const std::string &address, const std::string &name) {
  if (is_server(address)) return go({{}, false, address});
  connect(address, name);
}

void FilesWindow::connect(const std::string &address, const std::string &name, std::function<void()> then) {
  if (connection_) return n_alert(_("Still connecting to %s."), nde::printable(busy_with_).c_str());
  busy_with_ = name;
  connection_ = std::make_unique<Connection>(
      address, network_questions(name),
      [this, name, then = std::move(then)](const fs::path &folder, const std::string &error) {
        // By value: they go with the connection.
        const std::string drive = name, trouble = error;
        const fs::path path = folder;
        const auto next = then;
        const auto old = std::move(connection_);
        busy_with_.clear();
        show_status();
        if (!trouble.empty())
          return n_alert(_("There is no connection to %s: %s"), nde::printable(drive).c_str(), nde::printable(trouble).c_str());
        if (path.empty()) return;  // never mind
        shared_.changed();
        if (next) next();
        else go({path});
      });
  show_status();
}

void FilesWindow::add_network_drive() {
  const std::optional<NetworkDrive> drive = ask_network_drive();
  if (!drive) return;
  const auto keep = [this, drive = *drive] {
    std::erase_if(shared_.network_drives, [&drive](const NetworkDrive &d) { return d.address == drive.address; });
    shared_.network_drives.push_back(drive);
    if (!shared_.save_network_drives()) n_alert(_("The network drives can't be saved."));
  };
  keep();  // also when the server is off just now
  open_address(drive->address, drive->name);
}

void FilesWindow::leave(const fs::path &root) {
  each_pane([&](Pane &pane) {
    if (pane.place.is_folder() && std::ranges::mismatch(root, pane.place.folder).in1 == root.end())
      visit(pane, {{}, false, {}, true});
  });
}

void FilesWindow::unmount(const std::string &id, const fs::path &root) {
  shared_.leave(root);
  shared_.drives.unmount(id, [alive = std::weak_ptr<int>(alive_)](bool worked) {
    if (alive.expired()) return;
    if (worked) n_message(_("The disk can be taken out now."));
    else n_alert(_("The disk can't be unmounted. Is a program still using it?"));
  });
}

void FilesWindow::disconnect_drive(const fs::path &root) {
  shared_.leave(root);
  leaving_ = disconnect(root, [this](const std::string &error) {
    const std::string trouble = error;
    const auto old = std::move(leaving_);
    shared_.changed();
    if (!trouble.empty()) n_alert(_("The drive can't be disconnected: %s"), nde::printable(trouble).c_str());
  });
}

// --- going somewhere -----------------------------------------------------------

void FilesWindow::go(const Place &place) {
  if (place == here().place) return load(here());
  here().back.push_back(here().place);
  here().forward.clear();
  visit(here(), place);
}

void FilesWindow::go_to(const fs::path &typed) {
  if (typed.string().find("://") != std::string::npos) {
    if (const auto place = place_at(typed.string()); place && !place->is_folder()) return go(*place);
    if (const std::string address = clean_address(typed.string()); !address.empty())
      return open_address(address, name_of_address(address));
    const auto files = nde::files_from_addresses(typed.string());
    if (!files.empty()) return go_to(files[0]);
  }
  std::error_code error;
  fs::path path = (typed.is_absolute() ? typed : here().place.folder / typed).lexically_normal();
  if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();
  if (!fs::exists(path, error)) return n_alert(_("There is no %s."), nde::printable(path.string()).c_str());
  here().view->take_focus();
  if (fs::is_directory(path, error)) return go({path});
  here().select_next = {path};
  go({path.parent_path()});
}

void FilesWindow::step(std::vector<Place> Pane::*from, std::vector<Place> Pane::*to) {
  Pane &pane = here();
  if ((pane.*from).empty()) return;
  const Place place = (pane.*from).back();
  (pane.*from).pop_back();
  (pane.*to).push_back(pane.place);
  if (pane.place.is_folder() && place.is_folder() && pane.place.folder.parent_path() == place.folder)
    pane.select_next = {pane.place.folder};
  visit(pane, place);
}

bool FilesWindow::can_go_up() const {
  const Place &place = here().place;
  return place.is_folder() && place.folder.parent_path() != mounts_folder();  // the drive is all there is
}

void FilesWindow::go_up() {
  if (!can_go_up()) return;
  const fs::path folder = here().place.folder;
  if (folder == folder.root_path()) return go({{}, false, {}, true});
  here().select_next = {folder};  // where one comes from
  go({folder.parent_path()});
}

void FilesWindow::visit(Pane &pane, const Place &place) {
  pane.place = place;
  pane.tried = false;
  pane.trouble.clear();
  pane.filter.clear();
  pane.stop_finding();
  pane.found.clear();
  pane.all.clear();
  pane.error = 0;
  pane.free = 0;
  pane.view->set_look(shared_.look_of(place));
  pane.view->set_trash(place.trash);
  pane.view->set_far(is_remote(place.folder));
  pane.view->set_nothing("");
  pane.view->set_items({});
  pane.view->to_top();
  if (&pane == &here()) show_here();
  load(pane);
}

void FilesWindow::load(Pane &pane) {
  pane.loading.cancel();
  pane.listing = nullptr;
  if (!pane.place.network.empty()) return list_servers(pane);
  if (pane.place.computer) return list_disks(pane);
  std::error_code error;
  const bool far = is_remote(pane.place.folder);  // where even a look at the time may take long
  // Before it is read: what changes meanwhile is seen at the next look.
  if (!far) pane.time = fs::last_write_time(pane.place.trash ? shared_.data_home / "Trash" / "files" : pane.place.folder, error);
  pane.loading = N_Task::run(
      [far, place = pane.place, trashes = pane.place.trash ? shared_.trashes() : std::vector<fs::path>(),
       &types = shared_.types, look = shared_.look_of(pane.place), first = shared_.options.folders_first] {
        Listing listing = place.trash ? list_trash(trashes, types) : list_folder(place.folder, types, !far);
        sort_items(listing.items, look.sort, look.backwards, first);
        return listing;
      },
      [this, &pane](Listing listing) { loaded(pane, std::move(listing)); }, this);
}

void FilesWindow::loaded(Pane &pane, Listing listing) {
  pane.all = std::move(listing.items);
  pane.error = listing.error;
  pane.free = listing.free;
  if (&pane == &here()) {  // of what is shown
    tell_title();
    const std::string kind = pane.place.is_folder() ? "folder" : pane.place.trash ? "user-trash" : "computer";
    constexpr int kWindowIcon = 48;
    if (shared_.options.window_icon) icon(nde::icon_picture(kind, kWindowIcon).get());  // which it copies
    else icon(static_cast<const N_RGB_Image *>(nullptr));
  }
  show_items(pane);
  if (auto next = std::exchange(pane.select_next, {}); !next.empty()) pane.view->select(std::move(next));
  if (const auto name = std::exchange(pane.name_next, {}); !name.empty()) pane.view->ask_name(name);
}

// The file system first, then what UDisks knows.
void FilesWindow::list_disks(Pane &pane) {
  Listing listing;
  const auto add = [&listing](const std::string &name, const std::string &id, const fs::path &place, std::uint64_t size, const char *icon, bool far) {
    Item item;
    item.name = name;
    item.address = std::string(kDisk) + id;
    item.path = item.address;
    item.folder = true;
    item.original = place;
    item.size = size;
    item.type = icon;
    std::error_code error;
    if (const fs::space_info space = place.empty() || far ? fs::space_info{} : fs::space(place, error);
        !place.empty() && !far && !error && space.capacity > 0) {
      item.used = 1 - static_cast<double>(space.free) / static_cast<double>(space.capacity);
      item.size = space.capacity;
      item.note = nde::format(_("%s free"), bytes_text(space.available));
    } else {
      item.note = size > 0 ? bytes_text(size) : std::string();
    }
    listing.items.push_back(std::move(item));
  };
  add(_("File system"), "", "/", 0, "drive-harddisk", false);
  for (const nde::Drive &drive : shared_.drives.all())
    add(!drive.name.empty() ? drive.name : !drive.model.empty() ? drive.model : nde::format(_("Disk, %s"), bytes_text(drive.size)),
        drive.id, drive.place, drive.size,
        drive.folder ? drive.encrypted ? "folder-locked" : "folder-remote" : drive.removable ? "drive-removable-media" : "drive-harddisk", drive.far);
  loaded(pane, std::move(listing));
}

// Windows no longer tells the older way that gvfs can listen to by itself.
void FilesWindow::find_windows_computers(Pane &pane) {
  pane.stop_finding();
  pane.stop = std::make_shared<std::atomic<bool>>(false);
  pane.computers.clear();
  pane.is_looking = true;
  pane.finding = N_Task::run(
      [stop = pane.stop] { return find_computers(*stop); },
      [this, &pane](const std::vector<Computer> &found) {
        pane.is_looking = false;
        for (const Computer &computer : found) {
          Item item;
          item.path = item.address = "smb://" + computer.address + "/";
          item.name = computer.name;
          item.note = computer.address;
          item.folder = true;
          item.type = "network-server";
          pane.computers.push_back(std::move(item));
        }
        if (pane.listing) return;  // which will add them
        for (const Item &computer : pane.computers) add_computer(pane.all, computer);
        if (!pane.computers.empty()) pane.trouble.clear();
        show_items(pane);
      },
      this);
}

void FilesWindow::list_servers(Pane &pane) {
  pane.view->set_nothing(_("Looking around…"));
  pane.view->set_items({});
  if (pane.place.network == kWholeNetwork) find_windows_computers(pane);
  pane.listing = list_network(pane.place.network, [this, &pane](const std::vector<NetworkDrive> &found, const std::string &error) {
    const auto old = std::move(pane.listing);
    // A server that wants to be connected before it says what it has.
    if (error.find("not mounted") != std::string::npos && !connection_ && !pane.tried) {
      pane.tried = true;
      return connect(pane.place.network, name_of_address(pane.place.network), [this] {
        each_pane([this](Pane &one) {
          if (!one.place.network.empty()) load(one);
        });
      });
    }
    Listing listing;
    for (const NetworkDrive &drive : found) {
      Item item;
      item.path = item.address = drive.address;
      item.name = drive.name;
      item.folder = true;
      item.type = is_server(drive.address) ? "network-server" : "folder-remote";  // the names of its icon
      listing.items.push_back(std::move(item));
    }
    for (const Item &computer : pane.computers) add_computer(listing.items, computer);
    pane.trouble = listing.items.empty() ? error : std::string();
    const Look look = shared_.look_of(pane.place);
    sort_items(listing.items, look.sort, look.backwards);
    loaded(pane, std::move(listing));
  });
}

void FilesWindow::show_items(Pane &pane) {
  const std::string wanted = nde::plain(pane.filter);
  std::vector<Item> items;
  for (const Item &item : pane.all) {
    if ((item.hidden && !shared_.options.hidden) || !is_offered(item)) continue;
    if (!wanted.empty() && nde::plain(item.name).find(wanted) == std::string::npos) continue;
    items.push_back(item);
  }
  std::ranges::copy_if(pane.found, std::back_inserter(items), [this](const Item &item) { return is_offered(item); });
  FileView &view = *pane.view;
  if (pane.error) view.set_nothing(nde::format(_("This folder can't be read: %s"), std::string(std::strerror(pane.error))));
  else if (!pane.trouble.empty()) view.set_nothing(nde::format(_("The network can't be shown: %s"), nde::printable(pane.trouble)));
  else if (pane.is_looking && pane.all.empty()) view.set_nothing(_("Looking around…"));
  else if (!pane.place.network.empty() && pane.all.empty()) view.set_nothing(_("Nothing was found in the network."));
  else if (pane.is_finding) view.set_nothing(_("Searching in the folders below…"));
  else if (!wanted.empty()) view.set_nothing(_("Nothing has this in its name."));
  else view.set_nothing(pane.place.trash ? _("The trash is empty.") : _("This folder is empty."));
  view.set_items(std::move(items));
  if (&pane == &here()) show_status();
}

void FilesWindow::filter_changed() {
  Pane &pane = here();
  pane.filter = filter_->value();
  pane.stop_finding();
  pane.found.clear();
  constexpr std::size_t kLeast = 2;  // one letter is nearly everywhere
  const bool find = shared_.options.search_below && pane.place.is_folder() && !is_remote(pane.place.folder) &&
                    pane.filter.size() >= kLeast;
  pane.is_finding = find;
  show_items(pane);
  Ntk::remove_timeout(on_find, this);
  if (find) Ntk::add_timeout(kFindAfter, on_find, this);
}

void FilesWindow::on_find(void *data) {
  auto *self = static_cast<FilesWindow *>(data);
  self->each_pane([self](Pane &pane) {
    if (pane.is_finding) self->find_below(pane);
  });
}

void FilesWindow::find_below(Pane &pane) {
  *pane.stop = true;  // an older search
  pane.stop = std::make_shared<std::atomic<bool>>(false);
  const Look look = shared_.look_of(pane.place);
  pane.finding = N_Task::run(
      [folder = pane.place.folder, wanted = nde::plain(pane.filter), hidden = shared_.options.hidden,
       first = shared_.options.folders_first, look, &types = shared_.types, stop = pane.stop] {
        std::vector<Item> found = nexo::find_below(folder, wanted, hidden, nde::plain, types, *stop);
        sort_items(found, look.sort, look.backwards, first);
        return found;
      },
      [this, &pane](std::vector<Item> found) {
        pane.is_finding = false;
        pane.found = std::move(found);
        show_items(pane);
      },
      this);
}

void FilesWindow::show_status() {
  if (tabs_.empty()) return;  // a view that is being made
  if (bar_) show_what_is_chosen();
  const std::vector<Item> chosen = here().view->selected();
  std::string text = things_text(here().view->items().size());
  if (!chosen.empty() && chosen[0].address.empty()) {
    std::uint64_t size = 0;
    for (const Item &item : chosen) size += item.size;
    const auto count = static_cast<int>(chosen.size());
    text = nde::format(ngettext("%d selected", "%d selected", static_cast<unsigned long>(count)), count);
    if (size) text += " (" + bytes_text(size) + ")";
  }
  if (here().free > 0) text += " · " + nde::format(_("%s free"), bytes_text(here().free));
  if (here().is_finding) text += " · " + std::string(_("Searching in the folders below…"));
  if (!busy_with_.empty()) text = nde::format(_("Connecting to %s…"), nde::printable(busy_with_));
  status_->copy_label(text.c_str());
  status_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  redraw();
}

void FilesWindow::look() {
  for (const auto &one : tab().panes) {
    Pane &pane = *one;
    if (!pane.place.network.empty() || pane.place.computer || is_remote(pane.place.folder)) continue;
    std::error_code error;
    const auto time = fs::last_write_time(pane.place.trash ? shared_.data_home / "Trash" / "files" : pane.place.folder, error);
    if (!error && time != pane.time) load(pane);
    // It was removed, or its disk was taken out.
    if (error == std::errc::no_such_file_or_directory && !pane.place.trash) {
      fs::path up = pane.place.folder;
      while (up != up.root_path() && !fs::exists(up, error)) up = up.parent_path();
      visit(pane, {up});
    }
  }
}

void FilesWindow::on_look(void *self) {
  static_cast<FilesWindow *>(self)->look();
  Ntk::repeat_timeout(kLookAgain, on_look, self);
}

void FilesWindow::set_bookmark(const fs::path &folder, bool on) {
  std::string text;
  std::ifstream in(shared_.bookmarks_file);
  for (std::string line; std::getline(in, line);) {  // those of other kinds stay
    const auto files = nde::files_from_addresses(line.substr(0, line.find(' ')));
    if (files.empty() || files[0] != folder) text += line + "\n";
  }
  if (on) text += nde::file_address(folder) + "\n";
  if (!nde::write_file(shared_.bookmarks_file, text)) n_alert(_("The bookmark can't be saved."));
  shared_.changed();
}

bool FilesWindow::is_bookmark(const fs::path &folder) const {
  return std::ranges::any_of(read_bookmarks(shared_.bookmarks_file), [&folder](const auto &b) { return b.first == folder; });
}

}  // namespace nexo
