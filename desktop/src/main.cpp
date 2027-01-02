// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <algorithm>
#include <array>
#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <string_view>
#include <system_error>
#include <random>
#include <utility>

#include "displays.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "ask_for_files.hpp"
#include "places.hpp"
#include "launch.hpp"
#include "appimage.hpp"
#include "drive_info.hpp"
#include "menus.hpp"
#include "open_with.hpp"
#include "open_drive.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "run_app.hpp"
#include "screen.hpp"
#include "text.hpp"
#include "wallpaper_list.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;

constexpr const char *kFiles = "nexo-files";
constexpr const char *kFilesProgram = "org.nexodesktop.Files.desktop";
constexpr const char *kSettingsProgram = "org.nexodesktop.Settings.desktop";
// Every system has another way to follow a folder; a look at its time costs nothing.
constexpr double kLookAgain = 1;
constexpr double kWaitForSettings = 1;
constexpr double kMinute = 60;

bool running = true;

void quit() {
  running = false;
  // An open menu or message has an event loop of its own, which has to end first.
  if (N_Window *menu = Ntk::grab()) {
    Ntk::e_keysym = NTK_Escape;
    menu->handle(NTK_KEYBOARD);
  }
  while (N_Window *message = Ntk::modal()) message->hide();
}

class Desktop {
 public:
  Desktop() : context_(AppContext::from_environment()), settings_([this] { settings_changed(); }) {
    const char *home = std::getenv("HOME");
    if (home && *home == '/') {
      home_ = home;
      folder_ = desktop_folder(config_folders().front() / "user-dirs.dirs", *home_);
    }
    types_.load(data_folders());
    places_.load();
    Ntk::add_timeout(kWaitForSettings, on_start, this);
    the_desktop = this;
    Ntk::add_handler([](int event) {
      if (event == NTK_SCREEN_CONFIGURATION_CHANGED && the_desktop)
        Ntk::add_timeout(0, on_screens, the_desktop);
      return 0;
    });
  }
  ~Desktop() {
    the_desktop = nullptr;
    for (const auto handler : {on_start, on_screens, on_look, on_next}) Ntk::remove_timeout(handler, this);
  }
  Desktop(const Desktop &) = delete;
  Desktop &operator=(const Desktop &) = delete;

 private:
  // Which icons the user wants.
  struct Shown {
    bool files = true, drives = true, removable = true, home = false, trash = false;
    bool operator==(const Shown &) const = default;
  };

  // Not before the settings are known, or the default wallpaper would flash.
  void settings_changed() {
    if (screens_.empty()) Ntk::remove_timeout(on_start, this);
    if (screens_.empty()) make_screens();
    else apply();
  }

  void make_screens() {
    screens_.clear();
    shown_on_ = nullptr;
    for (int i = 0; i < Ntk::screen_count(); ++i) {
      Screen::Host host{.open = [this](const Entry &entry) { open(entry); },
                        .unmount = [this](const Entry &entry) { unmount(entry); },
                        .tell = [this](const Entry &entry) { show_drive_info(drives_, entry.drive, entry.path.string(), "nexo-desktop"); },
                        .trash = [this](const std::vector<Entry> &files) { trash(files); },
                        .show_properties = {},
                        .add_programs = [this](Menu &menu, const std::vector<Entry> &files) { add_programs(menu, files); },
                        .rename = [this](const Entry &entry, const std::string &name) {
                          rename(entry, name);
                        },
                        .make_folder = {}, .open_terminal = {},
                        .open_folder = {}, .open_settings = {},
                        .choose_picture = [this] { choose_picture(); },
                        .next_picture = [this] { next_picture(); }};
      if (folder_) {
        host.open_folder = [this] { open_file(*folder_); };
        host.make_folder = [this] { add_folder(); };
        host.open_terminal = [this] { open_terminal(); };
      }
      load_apps();
      if (has_program(kFiles))
        host.show_properties = [this](const std::vector<Entry> &files) {
          std::vector<std::string> command{kFiles, "--properties", "--"};
          for (const Entry &entry : files) command.push_back(entry.path.string());
          if (const int error = launch(command, {})) report(error, kFiles);
        };
      if (apps_.get(kSettingsProgram)) host.open_settings = [this] { open_settings(); };
      N_Group::current(nullptr);
      auto screen = std::make_unique<Screen>(i, settings_, places_, std::move(host));
      screen->show();
      screens_.push_back(std::move(screen));
    }
    name_monitors();
    styles_known_ = false;
    apply();
    Ntk::remove_timeout(on_look, this);
    Ntk::add_timeout(kLookAgain, on_look, this);
  }

  // What the monitors are called, for pictures of their own.
  void name_monitors() {
    monitors_.assign(screens_.size(), {});
    const std::vector<Display> displays = displays_.ok() ? displays_.read() : std::vector<Display>();
    for (std::size_t i = 0; i < screens_.size(); ++i) {
      int x = 0, y = 0, w = 0, h = 0;
      Ntk::screen_xywh(x, y, w, h, static_cast<int>(i));
      const float scale = Ntk::screen_scale(static_cast<int>(i));  // NTK's units are larger than pixels
      const auto at = std::ranges::find_if(displays, [&](const Display &d) {
        return d.on && std::lround(static_cast<float>(x) * scale) == d.x && std::lround(static_cast<float>(y) * scale) == d.y;
      });
      if (at != displays.end()) monitors_[i] = at->name;
    }
  }

  void apply() {
    WallpaperStyle style;
    std::map<std::string, std::string> own;
    Shown shown;
    if (settings_.available()) {
      style.picture = settings_.text(kWallpaper);
      style.fit = settings_.text(kWallpaperFit);
      style.pattern = pattern_by_name(settings_.text(kWallpaperPattern)).value_or(style.pattern);
      style.hue = hue_by_name(settings_.text(kWallpaperColour)).value_or(style.hue);
      shown = {.files = settings_.on(kDesktopIcons), .drives = settings_.on(kDesktopDrives),
               .removable = settings_.on(kDesktopRemovable), .home = settings_.on(kDesktopHome),
               .trash = settings_.on(kDesktopTrash)};
      own = read_monitor_files(settings_.text(kWallpaperOf));
      wait_for_next();
    }
    const bool other_theme = std::ranges::any_of(screens_, [](const auto &s) { return s->outdated(); });
    if (!styles_known_ || style != style_ || own != own_ || other_theme)
      for (std::size_t i = 0; i < screens_.size(); ++i) {
        WallpaperStyle here = style;
        if (const auto it = own.find(monitors_[i]); it != own.end()) here.picture = it->second;
        screens_[i]->set_style(here);
      }
    styles_known_ = true;
    style_ = style;
    own_ = std::move(own);
    if (shown != shown_) {
      shown_ = shown;
      show_entries();
    } else {
      look();
    }
  }

  // Each picture is shown for the whole time, also one that was chosen by hand.
  void wait_for_next() {
    const auto minutes = settings_.text(kWallpaper).empty() ? 0 : settings_.number(kWallpaperEvery);
    std::pair now(static_cast<long>(minutes), settings_.text(kWallpaper));
    if (now == turn_) return;
    turn_ = std::move(now);
    Ntk::remove_timeout(on_next, this);
    if (minutes > 0) Ntk::add_timeout(static_cast<double>(minutes) * kMinute, on_next, this);
  }

  void next_picture() {
    const fs::path current = settings_.text(kWallpaper);
    if (current.empty()) return;
    const std::string folder = settings_.text(kWallpaperFolder);
    const fs::path next = nde::next_picture(pictures_in(folder.empty() ? current.parent_path() : fs::path(folder)), current,
                                            settings_.on(kWallpaperShuffled), std::random_device{}());
    if (!next.empty() && next != current) settings_.set(kWallpaper, next.string());
  }

  // The folder's time changes when something is added, removed or renamed.
  void look() {
    std::array<int, 4> area{};  // the taskbar may have come or gone
    Ntk::screen_work_area(area[0], area[1], area[2], area[3], 0);
    if (std::exchange(area_, area) != area) screens_.front()->room_changed();
    std::error_code error;
    const auto time = folder_ ? fs::last_write_time(*folder_, error) : fs::file_time_type::min();
    const bool full = shown_.trash && has_trash();
    if (screens_.front().get() == shown_on_ && full == trash_full_) {
      if (!error && time == time_ && had_folder_) return;
      if (error && !had_folder_) return;
    }
    time_ = time;
    had_folder_ = !error;
    trash_full_ = full;
    show_entries();
  }

  // What stays comes first; sticks are last, so that nothing moves when one comes or goes.
  void show_entries() {
    shown_on_ = screens_.front().get();
    std::vector<Entry> entries;
    if (shown_.home && home_) entries.push_back(place(Entry::Kind::Home, "/home", *home_, _("Home"), {"user-home", "folder"}));
    if (shown_.drives) entries.push_back(place(Entry::Kind::Drive, "/", "/", _("File system"), {"drive-harddisk"}));
    if (shown_.trash)
      entries.push_back(place(Entry::Kind::Trash, "/trash", trash_files(), _("Trash"),
                              {trash_full_ ? "user-trash-full" : "user-trash", "user-trash"}));
    if (shown_.drives) add_drives(entries, false);
    if (shown_.files && folder_) std::ranges::move(list_files(*folder_, types_, data_folders(), context_), std::back_inserter(entries));
    if (shown_.removable) add_drives(entries, true);
    screens_.front()->set_entries(std::move(entries));
  }

  static Entry place(Entry::Kind kind, std::string key, fs::path path, std::string name, std::vector<std::string> icons) {
    Entry entry;
    entry.kind = kind;
    entry.key = std::move(key);
    entry.path = std::move(path);
    entry.name = std::move(name);
    entry.icons = std::move(icons);
    entry.folder = true;
    return entry;
  }

  void add_drives(std::vector<Entry> &entries, bool removable) const {
    for (const Drive &drive : drives_.all()) {
      if (drive.removable != removable) continue;
      Entry entry = place(Entry::Kind::Drive, "/drive/" + (drive.uuid.empty() ? drive.id : drive.uuid), drive.place,
                          drive_name(drive), {drive.folder ? drive.encrypted ? "folder-locked" : "folder-remote" : removable ? "drive-removable-media" : "drive-harddisk",
                           drive.folder ? "folder" : "drive-harddisk"});
      entry.drive = drive.id;
      if (drive.encrypted) entry.lock = drive.locked ? Entry::Lock::Closed : Entry::Lock::Open;
      entries.push_back(std::move(entry));
    }
  }

  static fs::path trash_files() { return data_folders().front() / "Trash" / "files"; }
  static bool has_trash() {
    std::error_code error;
    return fs::directory_iterator(trash_files(), error) != fs::directory_iterator() && !error;
  }

  void load_apps() { apps_.load(data_folders(), context_); }

  void open(const Entry &entry) {
    if (entry.kind == Entry::Kind::Trash) return open_trash();
    if (entry.is_away()) return mount(entry);
    if (!entry.app) return open_file(entry.path);
    load_apps();
    run_app(apps_, *entry.app, entry.app->command);
  }

  void open_file(const fs::path &file) {
    load_apps();
    nde::open_file(apps_, file, types_.type_of(file));
  }

  // Our file manager knows where things in the trash are from; another one shows the folder.
  void open_trash() {
    load_apps();
    const App *files = apps_.get(kFilesProgram);
    if (!files) return open_file(trash_files());
    std::vector<std::string> command = files->command;
    command.emplace_back("trash:");
    run_app(apps_, *files, command);
  }

  void mount(const Entry &entry) {
    const std::vector<Drive> all = drives_.all();
    const auto it = std::ranges::find(all, entry.drive, &Drive::id);
    if (it == all.end()) return;  // it has just been taken out
    open_drive(drives_, *it, "nexo-desktop", [this](const std::string &place) {
      if (!place.empty()) open_file(place);
    });
  }

  void unmount(const Entry &entry) {
    drives_.unmount(entry.drive, [](bool worked) {  // the icon shows when it has
      if (!worked) n_alert("%s", _("The disk can't be unmounted. Is a program still using it?"));
    });
  }

  // Shows what has come of work with a file.
  void report(int error, const std::string &name) {
    if (!screens_.empty()) show_entries();
    if (error == 0) return;
    if (error == EXDEV)
      n_alert(_("%s is on another disk, so it can't be moved to the trash."), name.c_str());
    else if (error == EINVAL) n_alert(_("%s can't be the name of a file."), name.c_str());
    else if (error == EEXIST) n_alert(_("There is a file named %s already."), name.c_str());
    else n_alert(_("That didn't work with %s: %s"), name.c_str(), std::strerror(error));
  }

  void rename(const Entry &entry, const std::string &name) {
    const fs::path file = entry.path;
    const int error = rename_file(file, name);
    if (error == 0) places_.rename(file.filename().string(), name);
    report(error, name);
    if (error == 0 && !screens_.empty()) screens_.front()->select_file(file.parent_path() / name);
  }

  void add_folder() {
    std::string name = _("New folder");
    const int error = make_folder(*folder_, name);
    report(error, name);
    if (error == 0 && !screens_.empty()) screens_.front()->ask_name(*folder_ / name);
  }

  // The one the user has chosen in the settings, whichever that is.
  void open_terminal() {
    load_apps();
    const App *terminal = terminal_app(apps_);
    if (!terminal) return n_alert("%s", _("There is no terminal."));
    if (const int error = launch(terminal->command, folder_->string())) report(error, printable(terminal->name));
  }

  // Up to the first one that doesn't work.
  void trash(const std::vector<Entry> &files) {
    int error = 0;
    std::string name;
    for (auto it = files.begin(); it != files.end() && error == 0; ++it) {
      error = move_to_trash(it->path, data_folders().front());
      name = printable(it->path.filename().string());
    }
    report(error, name);
  }

  void add_programs(Menu &menu, const std::vector<Entry> &files) {
    OpenWith what{.type = types_.type_of(files[0].path), .files = {}, .without = {}, .program = "nexo-desktop"};
    for (const Entry &entry : files) {
      if (entry.app || types_.type_of(entry.path) != what.type) return;  // a program's entry is started, and not opened
      what.files.push_back(entry.path);
    }
    load_apps();
    if (const fs::path file = files[0].path; files.size() == 1 && is_appimage(file)) {
      const bool kept = is_kept_appimage(file);
      menu.add_check(_("Among the programs"), kept, [file, kept] { keep_appimage(file, !kept); });
    }
    add_open_with(menu, apps_, types_, what);
  }

  void open_settings() {
    load_apps();
    const App *app = apps_.get(kSettingsProgram);
    if (!app) return;
    std::vector<std::string> command = app->command;
    command.emplace_back("--page=background");
    run_app(apps_, *app, command);
  }

  void choose_picture() {
    file_window_ = ask_for_files(background_question(style_.picture), [this](const FileAnswer &answer, bool) {
      const auto old = std::move(file_window_);
      if (!answer.files.empty()) settings_.set(kWallpaper, answer.files[0].string());
    });
  }

  static void on_next(void *data) {
    auto *self = static_cast<Desktop *>(data);
    self->next_picture();
    // The next change of the setting sets the time again; without one, it goes on from here.
    Ntk::add_timeout(static_cast<double>(self->turn_.first) * kMinute, on_next, self);
  }
  static void on_start(void *self) { static_cast<Desktop *>(self)->make_screens(); }
  static void on_look(void *self) {
    static_cast<Desktop *>(self)->look();
    Ntk::repeat_timeout(kLookAgain, on_look, self);
  }
  static void on_screens(void *data) {
    auto *self = static_cast<Desktop *>(data);
    if (self->screens_.empty()) return;  // still to come
    constexpr double kLater = 0.5;
    if (std::ranges::any_of(self->screens_, [](const auto &s) { return s->busy(); }) || Ntk::modal())
      return Ntk::add_timeout(kLater, on_screens, self);
    self->make_screens();
  }

  static Desktop *the_desktop;

  AppContext context_;
  Apps apps_;
  MimeTypes types_;
  std::optional<fs::path> home_, folder_;
  Places places_{config_file("desktop.conf")};
  fs::file_time_type time_{};
  std::array<int, 4> area_{};
  bool had_folder_ = false, trash_full_ = false, styles_known_ = false;
  Shown shown_;
  WallpaperStyle style_;
  Displays displays_;
  std::vector<std::string> monitors_;        // of the screens
  std::map<std::string, std::string> own_;  // the pictures of single ones
  std::pair<long, std::string> turn_;       // the minutes, and for which picture they count
  const Screen *shown_on_ = nullptr;  // which one has the entries
  std::vector<std::unique_ptr<Screen>> screens_;
  std::unique_ptr<Command> file_window_;
  Drives drives_{[this] {
    if (!screens_.empty()) show_entries();
  }};
  SettingsClient settings_;  // last: it calls the others
};

Desktop *Desktop::the_desktop = nullptr;

}  // namespace

}  // namespace nde

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-desktop %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-desktop [OPTION]\n"
                   "Shows the wallpaper, and the files and disks on the desktop.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-desktop: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  n_register_images();
  n_open_display();
  if (!nde::on_quit_signals(nde::quit)) {
    std::fputs("nexo-desktop: cannot set up signals\n", stderr);
    return 1;
  }
  const nde::Desktop desktop;
  nde::be_a_part_of_the_session("nexo-desktop");
  constexpr double kForever = 1e20;
  while (nde::running) Ntk::wait(kForever);
  return 0;
}
