// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Progress.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

#include <unistd.h>

#include "appimage.hpp"
#include "ask_for_files.hpp"
#include "file_work.hpp"
#include "drive_info.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "open_with.hpp"
#include "path_bar.hpp"
#include "places.hpp"
#include "properties.hpp"
#include "run_app.hpp"
#include "text.hpp"
#include "window.hpp"

// What a window does with files, its menus and its keys.

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr double kProgressAgain = 0.15;
constexpr std::string_view kDisk = "disk:";
constexpr const char *kViewer = "nexo-viewer";

std::vector<fs::path> paths_of(const std::vector<Item> &items) {
  std::vector<fs::path> out;
  for (const Item &item : items) out.push_back(item.path);
  return out;
}

std::string work_text(Work::Kind kind) {
  switch (kind) {
    case Work::Kind::Copy: return _("Copying");
    case Work::Kind::Move: return _("Moving");
    case Work::Kind::Trash: return _("Moving to the trash");
    case Work::Kind::Restore: return _("Putting back");
    case Work::Kind::Delete: return _("Deleting");
    case Work::Kind::Undo: return _("Undoing");
    case Work::Kind::Redo: return _("Doing it again");
  }
  return {};
}

// What went wrong, for people.
std::string error_text(const Work &work, int error) {
  if (error == EINVAL && (work.kind == Work::Kind::Copy || work.kind == Work::Kind::Move))
    return _("a folder can't go into itself");
  if (error == EEXIST) return _("there is something with this name already");
  if (error == ENOENT && work.kind == Work::Kind::Restore) return _("nobody has noted where it was");
  if (error == EIO && work.verify) return _("the copy isn't the same as the original, or the disk is failing");
  return std::strerror(error);
}

// What the system runs: a program, or a text that names one in its first line.
bool can_be_run(const Item &item) {
  if (item.folder || access(item.path.c_str(), X_OK) != 0) return false;
  std::ifstream in(item.path, std::ios::binary);
  std::array<char, 4> start{};
  if (!in.read(start.data(), start.size())) return false;
  const std::string_view text(start.data(), start.size());
  return text.starts_with("#!") || text == "\x7f" "ELF";
}

fs::path folder_of(const Item &item) { return item.address.starts_with(kDisk) ? item.original : item.path; }

}  // namespace

int menu_key(const Shortcuts &shortcuts, Action action) {
  const std::vector<nde::Shortcut> &keys = shortcuts[static_cast<std::size_t>(action)];
  if (keys.empty()) return 0;
  const nde::Shortcut &key = keys.front();
  return key.key | (key.control ? NTK_CTRL : 0) | (key.shift ? NTK_SHIFT : 0) | (key.alt ? NTK_ALT : 0);
}

// --- opening

void FilesWindow::open_selected() {
  const std::vector<Item> items = here().view->selected();
  if (shared_.question && std::ranges::none_of(items, &Item::folder)) return accept();
  if (here().place.trash) {
    if (!items.empty()) show_properties(items, shared_);
    return;
  }
  if (!items.empty() && items[0].address.starts_with(kDisk)) {
    if (!items[0].original.empty()) return go({items[0].original});
    return open_disk(items[0].address.substr(kDisk.size()));
  }
  if (!items.empty() && !items[0].address.empty()) return open_address(items[0].address, items[0].name);
  if (items.size() == 1 && items[0].folder) return go({items[0].path});
  constexpr std::size_t kMany = 10;
  if (items.size() > kMany &&
      n_choice("%s", _("Cancel"), _("Open all"), nullptr,
               nde::format(_("Really open %d things at once?"), static_cast<int>(items.size())).c_str()) != 1)
    return;
  const nde::Apps &apps = shared_.fresh_apps();
  for (const Item &item : items) {
    if (item.folder) open_tab({item.path});
    else if (run_script(item)) continue;
    // In the network it is only known by its name so far.
    else nde::open_file(apps, item.path, is_remote(item.path) ? shared_.types.type_of(item.path) : item.type);
  }
}

void FilesWindow::open_aside(const Item &item) {
  const fs::path folder = item.folder && (item.address.empty() || item.address.starts_with(kDisk)) ? folder_of(item) : fs::path();
  if (!folder.empty() && shared_.options.middle_opens_tab) open_tab({folder});
}

void FilesWindow::open_items_in_tabs() {
  for (const Item &item : here().view->selected())
    if (item.folder && item.address.empty()) open_tab({item.path});
}

bool FilesWindow::run_script(const Item &item) {
  if (shared_.options.scripts == Scripts::Never || is_remote(item.path) || !can_be_run(item) || nde::is_appimage(item.path)) return false;
  if (shared_.options.scripts == Scripts::Ask) {
    const std::string question = nde::format(_("%s is a program. What is to be done with it?"), nde::printable(item.name));
    const int answer = n_choice("%s", _("Cancel"), _("Open"), _("Run"), question.c_str());
    if (answer != 2) return answer == 0;
  }
  run_program(item);
  return true;
}

void FilesWindow::run_program(const Item &item) {
  if (const int error = nde::launch({item.path.string()}, item.path.parent_path().string()))
    n_alert(_("That didn't work with %s: %s"), nde::printable(item.name).c_str(), std::strerror(error));
}

void FilesWindow::add_open_with(nde::Menu &menu, const std::vector<Item> &items) {
  const std::string &type = items[0].type;
  if (std::ranges::any_of(items, [&](const Item &i) { return i.type != type; })) return;
  const bool one = items.size() == 1;
  if (one && !is_remote(items[0].path) && nde::is_appimage(items[0].path)) {
    const fs::path file = items[0].path;
    const bool kept = nde::is_kept_appimage(file);
    menu.add_check(_("Among the programs"), kept, [file, kept] { nde::keep_appimage(file, !kept); });
  } else if (one && !is_remote(items[0].path) && can_be_run(items[0])) {
    menu.add(_("Run"), "media-playback-start-symbolic", [this, item = items[0]] { run_program(item); });
  }
  nde::add_open_with(menu, shared_.fresh_apps(), shared_.types, {.type = type, .files = paths_of(items), .without = {}, .program = "nexo-files"});
}

// --- menus

void FilesWindow::add_choice(nde::Menu &menu, Action action, const char *icon) {
  const auto info = std::ranges::find(actions(), action, &ActionInfo::action);
  menu.add(_(info->title), [this, action] { run(action); }, icon ? nde::first_icon({icon}, nde::kMenuIcon) : nullptr);
  if (const int key = menu_key(shared_.options.shortcuts, action)) menu.show_key(key);
}

void FilesWindow::add_view_choices(nde::Menu &menu) {
  const Look look = shared_.look_of(here().place);
  menu.begin(_("Order"), nde::first_icon({"view-sort-ascending-symbolic"}, nde::kMenuIcon));
  const std::array<std::pair<Sort, std::string>, 4> sorts{
      {{Sort::Name, _("Name")}, {Sort::Size, _("Size")}, {Sort::Type, _("Type")}, {Sort::Time, _("Time")}}};
  for (const auto &[sort, name] : sorts)
    menu.add_check(name, look.sort == sort, [this, sort = sort, look] {
      if (look.sort != sort) sort_by(sort);
    });
  menu.divider();
  menu.add_check(_("Backwards"), look.backwards, [this, look] { sort_by(look.sort); });
  menu.end();
  menu.begin(_("View"), nde::first_icon({"view-list-symbolic"}, nde::kMenuIcon));
  const std::array<std::pair<Layout, Action>, 3> layouts{
      {{Layout::Icons, Action::Icons}, {Layout::List, Action::List}, {Layout::Beside, Action::Beside}}};
  for (const auto &[layout, action] : layouts) {
    add_choice(menu, action);
    menu.check_last(look.layout == layout);
  }
  menu.divider();
  add_choice(menu, Action::Larger, "zoom-in-symbolic");
  add_choice(menu, Action::Smaller, "zoom-out-symbolic");
  add_choice(menu, Action::UsualSize, "zoom-original-symbolic");
  menu.divider();
  add_choice(menu, Action::SidePane);
  menu.check_last(shared_.options.side_pane);
  add_choice(menu, Action::Split);
  menu.check_last(tab().panes.size() > 1);
  menu.end();
  add_choice(menu, Action::Hidden);
  menu.check_last(shared_.options.hidden);
}

void FilesWindow::add_folder_choices(nde::Menu &menu) {
  const Place &place = here().place;
  if (place.trash) {
    menu.add(_("Empty the trash…"), "user-trash-full-symbolic", [this] { empty_trash(); });
    if (here().all.empty()) menu.disable_last();
    menu.divider();
  }
  if (place.is_folder()) {
    add_choice(menu, Action::NewFolder, "folder-new-symbolic");
    add_choice(menu, Action::NewFile, "document-new-symbolic");
    add_choice(menu, Action::Paste, "edit-paste-symbolic");
    add_choice(menu, Action::SelectAll, "edit-select-all-symbolic");
    menu.divider();
    if (std::ranges::any_of(here().all, [](const Item &item) { return item.type.starts_with("image/"); }) && nde::has_program(kViewer)) {
      menu.add(_("Browse the pictures"), "image-x-generic-symbolic", [this, folder = place.folder] { browse_pictures(folder); });
      menu.divider();
    }
  }
  add_choice(menu, Action::Undo, "edit-undo-symbolic");
  if (!shared_.history.can_undo()) menu.disable_last();
  add_choice(menu, Action::Redo, "edit-redo-symbolic");
  if (!shared_.history.can_redo()) menu.disable_last();
  menu.divider();
}

void FilesWindow::add_disk_choices(nde::Menu &menu, const Item &item) {
  menu.add(_("Open"), "document-open-symbolic", [this] { open_selected(); });
  const std::string id = item.address.substr(kDisk.size());
  if (!item.original.empty()) {
    menu.add(_("Open in a new tab"), "tab-new-symbolic", [this, place = item.original] { open_tab({place}); });
    menu.add(_("Open a terminal here"), "utilities-terminal-symbolic", [this, place = item.original] { open_terminal(place); });
    if (!id.empty()) menu.add(_("Unmount this disk"), "media-eject-symbolic", [this, id, place = item.original] { unmount(id, place); });
  }
  menu.add(_("Information"), "dialog-information-symbolic", [this, id, place = item.original] {
    nde::show_drive_info(shared_.drives, id, place.string(), "nexo-files");
  });
}

void FilesWindow::add_item_choices(nde::Menu &menu, const std::vector<Item> &items) {
  if (here().place.trash) {
    menu.add(_("Put back"), "edit-undo-symbolic", [this, items] { work_on(Work::Kind::Restore, items); });
    menu.add(_("Delete forever…"), "edit-delete-symbolic", [this] { delete_selected(); });
    menu.divider();
    menu.add(_("Properties"), "document-properties-symbolic", [this, items] { show_properties(items, shared_); });
    return;
  }
  if (items[0].address.starts_with(kDisk)) return add_disk_choices(menu, items[0]);
  menu.add(_("Open"), "document-open-symbolic", [this] { open_selected(); });
  if (!items[0].address.empty()) {
    menu.add(_("Keep in the list at the left"), "bookmark-new-symbolic", [this, item = items[0]] {
      std::erase_if(shared_.network_drives, [&item](const NetworkDrive &d) { return d.address == item.address; });
      shared_.network_drives.push_back({item.address, item.name});
      if (!shared_.save_network_drives()) n_alert(_("The network drives can't be saved."));
    });
    return;
  }
  if (std::ranges::all_of(items, &Item::folder)) add_choice(menu, Action::OpenInTab, "tab-new-symbolic");
  if (items.size() == 1 && items[0].folder) {
    const fs::path path = items[0].path;
    if (!shared_.question) menu.add(_("Open in a new window"), "window-new-symbolic", [this, path] { shared_.open_window({path}); });
    if (nde::has_program(kViewer)) menu.add(_("Browse the pictures"), "image-x-generic-symbolic", [this, path] { browse_pictures(path); });
    menu.add(_("Open a terminal here"), "utilities-terminal-symbolic", [this, path] { open_terminal(path); });
    menu.add_check(_("In the list at the left"), is_bookmark(path), [this, path] { set_bookmark(path, !is_bookmark(path)); });
  }
  if (items.size() == 1 && !items[0].note.empty())
    menu.add(_("Show it in its folder"), "folder-open-symbolic", [this, path = items[0].path] { go_to(path); });
  add_open_with(menu, items);
  menu.divider();
  add_choice(menu, Action::Cut, "edit-cut-symbolic");
  add_choice(menu, Action::Copy, "edit-copy-symbolic");
  if (!shared_.question) {  // that is such a window itself
    add_choice(menu, Action::MoveTo, "go-jump-symbolic");
    add_choice(menu, Action::CopyTo, "edit-copy-symbolic");
  }
  menu.divider();
  if (items.size() == 1) add_choice(menu, Action::Rename, "document-edit-symbolic");
  add_choice(menu, Action::Trash, "user-trash-symbolic");
  if (shared_.options.offer_delete) add_choice(menu, Action::Delete, "edit-delete-symbolic");
  menu.divider();
  add_choice(menu, Action::Properties, "document-properties-symbolic");
}

void FilesWindow::show_menu(int x, int y) {
  nde::Menu menu;
  const std::vector<Item> items = here().view->selected();
  if (!items.empty()) {
    add_item_choices(menu, items);
  } else {
    add_folder_choices(menu);
    add_view_choices(menu);
    if (here().place.is_folder()) {
      menu.divider();
      add_choice(menu, Action::Terminal, "utilities-terminal-symbolic");
      add_choice(menu, Action::Properties, "document-properties-symbolic");
    }
  }
  menu.show_at(x, y, 0, 0);
}

void FilesWindow::show_main_menu() {
  nde::Menu menu;
  add_choice(menu, Action::NewTab, "tab-new-symbolic");
  add_choice(menu, Action::NewWindow, "window-new-symbolic");
  menu.divider();
  add_folder_choices(menu);
  add_view_choices(menu);
  menu.divider();
  if (here().place.is_folder()) {
    const fs::path folder = here().place.folder;
    add_choice(menu, Action::Bookmark);
    menu.check_last(is_bookmark(folder));
    add_choice(menu, Action::Terminal, "utilities-terminal-symbolic");
    for (const nde::Drive &drive : shared_.drives.all()) {
      const fs::path root = drive.place;
      if (root.empty() || root == "/" || std::ranges::mismatch(root, folder).in1 != root.end()) continue;
      menu.add(_("Unmount this disk"), "media-eject-symbolic", [this, id = drive.id, root] { unmount(id, root); });
      break;
    }
  }
  if (has_network()) menu.add(_("Add a network drive…"), "list-add-symbolic", [this] { add_network_drive(); });
  menu.divider();
  add_choice(menu, Action::Preferences, "preferences-system-symbolic");
  menu.show_at(*menu_key_);
}

void FilesWindow::sort_by(Sort by) {
  Look look = shared_.look_of(here().place);
  look.backwards = by == look.sort && !look.backwards;
  look.sort = by;
  set_look(look);
}

// --- work with files

void FilesWindow::copy(bool cut) {
  const std::vector<Item> items = here().view->selected();
  if (!items.empty() && here().place.is_folder()) shared_.clipboard.put(paths_of(items), cut);
}

void FilesWindow::paste() {
  if (!here().place.is_folder()) return;
  shared_.clipboard.take([this, alive = std::weak_ptr<int>(alive_), folder = here().place.folder](
                             const FileClipboard::Files &files, bool cut) {
    if (alive.expired() || files.empty()) return;
    transfer(cut ? Work::Kind::Move : Work::Kind::Copy, files, folder);
    if (cut) shared_.clipboard.clear();
  });
}

Work FilesWindow::work(Work::Kind kind, std::vector<fs::path> files, const fs::path &folder) const {
  Work out{kind, std::move(files), folder, Clash::Skip, shared_.data_home};
  out.verify = shared_.options.verify;
  out.in_parts = shared_.options.in_parts;
  return out;
}

void FilesWindow::start(Work work) {
  jobs_.add(std::move(work));
  Ntk::remove_timeout(on_progress, this);
  Ntk::add_timeout(kProgressAgain, on_progress, this);
}

void FilesWindow::transfer(Work::Kind kind, std::vector<fs::path> files, const fs::path &folder) {
  Work wanted = work(kind, std::move(files), folder);
  const auto same = clashes(wanted);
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
      case 1: wanted.clash = Clash::KeepBoth; break;
      case 2: wanted.clash = Clash::Replace; break;
      default: break;
    }
  }
  start(std::move(wanted));
}

void FilesWindow::dropped(std::vector<fs::path> files, const Place &place) {
  dropped_ = std::move(files);
  dropped_on_ = place;
  Ntk::remove_timeout(on_dropped, this);
  Ntk::add_timeout(0, on_dropped, this);
}

// What is asked about it needs the mouse, which the drag still has.
void FilesWindow::on_dropped(void *self) {
  constexpr double kAgain = 0.02;
  if (FileView::is_dragging()) return Ntk::add_timeout(kAgain, on_dropped, self);
  static_cast<FilesWindow *>(self)->take_dropped();
}

void FilesWindow::take_dropped() {
  const std::vector<fs::path> files = std::exchange(dropped_, {});
  const Place on = std::exchange(dropped_on_, {});
  if (files.empty()) return;
  // While choosing it only shows where the files are.
  if (shared_.question) return go_to(files[0]);
  if (on.trash) return start(work(Work::Kind::Trash, files));
  if (!on.is_folder() || on.folder.empty()) return;
  const fs::path &to = on.folder;
  if (std::ranges::all_of(files, [&to](const fs::path &f) { return f.parent_path() == to || f == to; })) return;
  nde::Menu menu;
  menu.add(_("Move here"), "go-jump-symbolic", [&] { transfer(Work::Kind::Move, files, to); });
  menu.add(_("Copy here"), "edit-copy-symbolic", [&] { transfer(Work::Kind::Copy, files, to); });
  menu.divider();
  menu.add(_("Cancel"), "process-stop-symbolic", [] {});
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
}

void FilesWindow::send_selected(Work::Kind kind) {
  const std::vector<Item> items = here().view->selected();
  if (asking_ || shared_.question || here().place.trash || items.empty() || !items[0].address.empty()) return;
  const bool moves = kind == Work::Kind::Move;
  nde::FileQuestion question;
  question.kind = nde::FileQuestion::Kind::Folder;
  question.title = moves ? _("Move to which folder?") : _("Copy to which folder?");
  question.accept = moves ? _("Move here") : _("Copy here");
  question.where = items[0].path.parent_path();
  question.parent = nde::id_of(*this);
  asking_ = nde::ask_for_files(question, [this, kind, files = paths_of(items)](const nde::FileAnswer &answer, bool worked) {
    const auto old = std::move(asking_);  // it has this function, too
    if (!worked) return n_alert("%s", _("The window to choose a folder can't be opened."));
    if (answer.files.empty()) return;
    const fs::path &to = answer.files[0];
    if (kind == Work::Kind::Move && std::ranges::all_of(files, [&to](const fs::path &f) { return f.parent_path() == to; })) return;
    transfer(kind, files, to);
  });
}

void FilesWindow::make_folder() {
  if (!here().place.is_folder()) return;
  std::string name = _("New folder");
  if (const int error = nde::make_folder(here().place.folder, name))
    return n_alert(_("That didn't work with %s: %s"), name.c_str(), std::strerror(error));
  made(here().place.folder / name);
}

void FilesWindow::make_file() {
  if (!here().place.is_folder()) return;
  std::string name = _("New file");
  if (const int error = nde::make_file(here().place.folder, name))
    return n_alert(_("That didn't work with %s: %s"), name.c_str(), std::strerror(error));
  made(here().place.folder / name);
}

void FilesWindow::made(const fs::path &file) {
  shared_.history.add({{Change::Kind::Made, file, {}}});
  here().name_next = file;
  load(here());
}

void FilesWindow::rename_selected() {
  const std::vector<Item> items = here().view->selected();
  if (items.size() == 1 && here().place.is_folder()) here().view->ask_name(items[0].path);
}

void FilesWindow::rename(const Item &item, const std::string &name) {
  const int error = nde::rename_file(item.path, name);
  const std::string shown = nde::printable(name);
  if (error == 0) {
    const fs::path now = item.path.parent_path() / name;
    here().select_next = {now};
    shared_.history.add({{Change::Kind::Moved, item.path, now}});
    for (Item &found : here().found)
      if (found.path == item.path) {
        found.path = now;
        found.name = name;
      }
  }
  load(here());
  if (error == EINVAL) n_alert(_("%s can't be the name of a file."), shown.c_str());
  else if (error == EEXIST) n_alert(_("There is something named %s already."), shown.c_str());
  else if (error) n_alert(_("That didn't work with %s: %s"), shown.c_str(), std::strerror(error));
}

void FilesWindow::work_on(Work::Kind kind, const std::vector<Item> &items) {
  if (items.empty() || !items[0].address.empty()) return;
  start(work(kind, paths_of(items)));
}

void FilesWindow::trash_selected() {
  if (here().place.trash) return delete_selected();
  work_on(Work::Kind::Trash, here().view->selected());
}

void FilesWindow::delete_selected() {
  const std::vector<Item> items = here().view->selected();
  if (items.empty() || !items[0].address.empty()) return;
  const auto count = static_cast<int>(items.size());
  const std::string question =
      count == 1 ? nde::format(_("Delete %s forever?"), nde::printable(items[0].name))
                 : nde::format(ngettext("Delete %d thing forever?", "Delete %d things forever?",
                                        static_cast<unsigned long>(count)), count);
  if (n_choice("%s", _("Cancel"), _("Delete"), nullptr, question.c_str()) == 1) work_on(Work::Kind::Delete, items);
}

void FilesWindow::empty_trash() {
  Work all = work(Work::Kind::Delete, {});  // what is there now, not what comes meanwhile
  for (const Item &item : list_trash(shared_.trashes(), shared_.types).items) all.files.push_back(item.path);
  if (all.files.empty()) return;
  if (n_choice("%s", _("Cancel"), _("Empty"), nullptr, _("Delete all that is in the trash forever?")) == 1) start(std::move(all));
}

void FilesWindow::undo() {
  if (!shared_.history.can_undo()) return;
  Work back = work(Work::Kind::Undo, {});
  back.changes = shared_.history.take_undo();
  start(std::move(back));
}

void FilesWindow::redo() {
  if (!shared_.history.can_redo()) return;
  Work again = work(Work::Kind::Redo, {});
  again.changes = shared_.history.take_redo();
  start(std::move(again));
}

void FilesWindow::finished(const Work &work, const Outcome &outcome) {
  on_progress(this);
  if (work.kind == Work::Kind::Undo) shared_.history.undone(outcome.changes);
  else if (work.kind == Work::Kind::Redo) shared_.history.redone(outcome.changes);
  else shared_.history.add(outcome.changes);
  if (work.kind != Work::Kind::Restore)
    for (const fs::path &file : outcome.made)
      if (file.parent_path() == here().place.folder) here().select_next.insert(file);
  for (const auto &pane : tab().panes) {
    std::error_code error;
    std::erase_if(pane->found, [&error](const Item &item) { return !fs::exists(fs::symlink_status(item.path, error)); });
    load(*pane);
  }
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
    start(this->work(Work::Kind::Delete, elsewhere));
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
  if (all > 1) text += " (" + bytes_text(done) + " / " + bytes_text(all) + ")";
  self->job_text_->copy_label(text.c_str());
  self->job_bar_->indeterminate(all == 0);
  if (all > 0) self->job_bar_->value(static_cast<float>(std::min(100.0 * static_cast<double>(done) / static_cast<double>(all), 100.0)));
  Ntk::add_timeout(kProgressAgain, on_progress, data);
}

void FilesWindow::browse_pictures(const fs::path &folder) {
  if (const int error = nde::launch({kViewer, "--", folder.string()}, {}))
    n_alert(_("That didn't work with %s: %s"), kViewer, std::strerror(error));
}

void FilesWindow::open_terminal(const fs::path &folder) {
  const nde::App *terminal = nde::terminal_app(shared_.fresh_apps());
  if (!terminal) return n_alert(_("There is no terminal."));
  if (const int error = nde::launch(terminal->command, folder.string()))
    n_alert(_("That didn't work with %s: %s"), nde::printable(terminal->name).c_str(), std::strerror(error));
}

void FilesWindow::show_folder(const fs::path &folder) {
  const auto item = read_one(folder, shared_.types);
  if (!item) return n_alert(_("That didn't work with %s: %s"), shown_name(folder).c_str(), std::strerror(errno));
  show_properties({*item}, shared_);
}

void FilesWindow::close() {
  if (jobs_.busy() && n_choice("%s", _("Go on"), _("Stop and close"), nullptr,
                               _("This window is still working on files. Stop that?")) != 1)
    return;
  shared_.close_window(this);
}

// --- the keyboard --------------------------------------------------------------

void FilesWindow::run(Action action) {
  const Place place = here().place;
  Look look = shared_.look_of(place);
  const auto lay_out = [&](Layout layout) {
    look.layout = layout;
    set_look(look);
  };
  switch (action) {
    case Action::NewTab: return open_tab(place);
    case Action::NewWindow: return open_elsewhere(place);
    case Action::ReopenTab: return reopen_tab();
    case Action::CloseTab: return close_tab(tab_);
    case Action::CloseWindow: return close();
    case Action::NextTab: return step_tab(1);
    case Action::PreviousTab: return step_tab(-1);
    case Action::Split: return split();
    case Action::OtherSide: return other_side();
    case Action::Preferences: return shared_.show_preferences();
    case Action::Open: return open_selected();
    case Action::OpenInTab: return open_items_in_tabs();
    case Action::NewFolder: return make_folder();
    case Action::NewFile: return make_file();
    case Action::Terminal:
      if (place.is_folder()) open_terminal(place.folder);
      return;
    case Action::Properties:
      if (const auto items = here().view->selected(); items.empty() && place.is_folder()) show_folder(place.folder);
      else if (!items.empty() && items[0].address.empty()) show_properties(items, shared_);
      return;
    case Action::Undo: return undo();
    case Action::Redo: return redo();
    case Action::Cut: return copy(true);
    case Action::Copy: return copy(false);
    case Action::Paste: return paste();
    case Action::MoveTo: return send_selected(Work::Kind::Move);
    case Action::CopyTo: return send_selected(Work::Kind::Copy);
    case Action::Rename: return rename_selected();
    case Action::Trash: return trash_selected();
    case Action::Delete: return delete_selected();
    case Action::SelectAll: return here().view->select_all();
    case Action::InvertSelection: return here().view->select_others();
    case Action::Back: return step(&Pane::back, &Pane::forward);
    case Action::Forward: return step(&Pane::forward, &Pane::back);
    case Action::Up: return go_up();
    case Action::Home: return go({shared_.home});
    case Action::Computer: return go({{}, false, {}, true});
    case Action::Address: return path_->edit();
    case Action::Search: return static_cast<void>(filter_->take_focus());
    case Action::Bookmark:
      if (place.is_folder()) set_bookmark(place.folder, !is_bookmark(place.folder));
      return;
    case Action::Reload: return load(here());
    case Action::Icons: return lay_out(Layout::Icons);
    case Action::List: return lay_out(Layout::List);
    case Action::Beside: return lay_out(Layout::Beside);
    case Action::Hidden:
      shared_.options.hidden = !shared_.options.hidden;
      return shared_.options_changed();
    case Action::SidePane:
      shared_.options.side_pane = !shared_.options.side_pane;
      return shared_.options_changed();
    case Action::Larger: return zoom(1);
    case Action::Smaller: return zoom(-1);
    case Action::UsualSize: return zoom(0);
    case Action::Count: return;
  }
}

bool FilesWindow::shortcut() {
  const int key = Ntk::event_key();
  // What is meant for a text must never be done to the files.
  const bool typing = dynamic_cast<N_Input *>(Ntk::focus()) != nullptr;
  constexpr std::array<int, 8> kForText{'c', 'x', 'v', 'a', 'z', 'y', NTK_Delete, NTK_BackSpace};
  if (typing && std::ranges::find(kForText, key) != kForText.end()) return false;
  const auto action = nde::action_with(shared_.options.shortcuts, {.key = key, .control = Ntk::event_ctrl() != 0,
                                                                   .shift = Ntk::event_shift() != 0, .alt = Ntk::event_alt() != 0});
  if (action) {
    run(static_cast<Action>(*action));
    return true;
  }
  if (!typing && std::string_view(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())) == "/") {
    path_->edit("/");
    return true;
  }
  if (key != NTK_Escape) return false;
  const bool filtered = filter_->size() > 0;
  if (filtered) {
    filter_->value("");
    filter_changed();
  }
  if (shared_.question && !filtered) {
    close();
    return true;
  }
  path_->stop_editing();
  here().view->take_focus();
  return true;  // it doesn't close the window
}

int FilesWindow::handle(int event) {
  if (event == NTK_PUSH && (Ntk::event_button() == NTK_BACK_MOUSE || Ntk::event_button() == NTK_FORWARD_MOUSE)) {
    if (Ntk::event_button() == NTK_BACK_MOUSE) step(&Pane::back, &Pane::forward);
    else step(&Pane::forward, &Pane::back);
    return 1;
  }
  if (event == NTK_MOUSEWHEEL && Ntk::event_ctrl() && Ntk::event_dy() != 0) {
    zoom(Ntk::event_dy() < 0 ? 1 : -1);
    return 1;
  }
  // A group would take Enter for itself, to go to its next part.
  const bool enter = Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter;
  if (event == NTK_SHORTCUT && enter) {
    if (shortcut()) return 1;
    if (!shared_.question || Ntk::focus() != here().view) return 0;
    accept();  // nothing is selected: the folder itself may be what is wanted
    return 1;
  }
  if (N_Double_Window::handle(event)) return 1;
  return event == NTK_SHORTCUT && shortcut() ? 1 : 0;
}

}  // namespace nexo
