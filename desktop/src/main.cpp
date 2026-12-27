// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <NTK/N_File_Chooser.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <algorithm>
#include <cerrno>
#include <array>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

#include "file_work.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "places.hpp"
#include "quit_signals.hpp"
#include "screen.hpp"
#include "text.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;

constexpr const char *kSettingsProgram = "org.nexodesktop.Settings.desktop";
// Every system has another way to follow a folder; a look at its time costs nothing.
constexpr double kLookAgain = 1;
constexpr double kWaitForSettings = 1;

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
    if (home && *home == '/') folder_ = desktop_folder(config_folders().front() / "user-dirs.dirs", home);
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
    for (const auto handler : {on_start, on_screens, on_look}) Ntk::remove_timeout(handler, this);
  }
  Desktop(const Desktop &) = delete;
  Desktop &operator=(const Desktop &) = delete;

 private:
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
                        .trash = [this](const Entry &entry) { trash(entry); },
                        .rename = [this](const Entry &entry, const std::string &name) {
                          rename(entry, name);
                        },
                        .make_folder = {},
                        .open_folder = {}, .open_settings = {},
                        .choose_picture = [this] { choose_picture(); }};
      if (folder_) {
        host.open_folder = [this] { open_file(*folder_); };
        host.make_folder = [this] { add_folder(); };
      }
      load_apps();
      if (apps_.get(kSettingsProgram)) host.open_settings = [this] { open_settings(); };
      N_Group::current(nullptr);
      auto screen = std::make_unique<Screen>(i, settings_, places_, std::move(host));
      screen->show();
      screens_.push_back(std::move(screen));
    }
    styles_known_ = false;
    apply();
    Ntk::remove_timeout(on_look, this);
    Ntk::add_timeout(kLookAgain, on_look, this);
  }

  void apply() {
    WallpaperStyle style;
    bool icons = true;
    if (settings_.available()) {
      style.picture = settings_.text(kWallpaper);
      style.fit = settings_.text(kWallpaperFit);
      style.pattern = pattern_by_name(settings_.text(kWallpaperPattern)).value_or(style.pattern);
      style.hue = hue_by_name(settings_.text(kWallpaperColour)).value_or(style.hue);
      icons = settings_.on(kDesktopIcons);
    }
    if (!styles_known_ || style != style_)
      for (const auto &screen : screens_) screen->set_style(style);
    styles_known_ = true;
    style_ = style;
    if (icons != icons_) {
      icons_ = icons;
      read_folder();
    } else {
      look();
    }
  }

  // The folder's time changes when something is added, removed or renamed.
  void look() {
    std::array<int, 4> area{};  // the taskbar may have come or gone
    Ntk::screen_work_area(area[0], area[1], area[2], area[3], 0);
    if (std::exchange(area_, area) != area) screens_.front()->room_changed();
    std::error_code error;
    const auto time = folder_ ? fs::last_write_time(*folder_, error) : fs::file_time_type::min();
    if (screens_.front().get() == shown_on_ && !error && time == time_ && had_folder_) return;
    if (error && !had_folder_ && screens_.front().get() == shown_on_) return;
    time_ = time;
    had_folder_ = !error;
    read_folder();
  }

  void read_folder() {
    shown_on_ = screens_.front().get();
    std::vector<Entry> entries;
    if (icons_ && folder_) entries = list_files(*folder_, types_, data_folders(), context_);
    screens_.front()->set_entries(std::move(entries));
  }

  void load_apps() { apps_.load(data_folders(), context_); }

  void run(const App &app, const std::vector<std::string> &wanted) {
    std::vector<std::string> command = wanted;
    if (app.terminal) {
      const App *terminal = apps_.with_category("TerminalEmulator");
      if (!terminal) return n_alert(_("There is no terminal to run %s in."), app.name.c_str());
      command = terminal->command;
      command.emplace_back("-e");
      command.insert(command.end(), wanted.begin(), wanted.end());
    }
    if (const int error = launch(command, app.folder))
      n_alert(_("%s could not be started: %s"), app.name.c_str(), std::strerror(error));
  }

  void open(const Entry &entry) {
    if (!entry.app) return open_file(entry.path);
    load_apps();
    run(*entry.app, entry.app->command);
  }

  void open_file(const fs::path &file) {
    load_apps();
    const App *app = app_for_type(types_.type_of(file), apps_);
    if (!app)
      return n_alert(_("There is no program that opens %s."), file.filename().string().c_str());
    run(*app, split_command(app->exec, *app, app->file, file.string()));
  }

  // Shows what has come of work with a file.
  void report(int error, const std::string &name) {
    if (!screens_.empty()) read_folder();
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

  void trash(const Entry &entry) {
    report(move_to_trash(entry.path, data_folders().front()), printable(entry.path.filename().string()));
  }

  void open_settings() {
    load_apps();
    const App *app = apps_.get(kSettingsProgram);
    if (!app) return;
    std::vector<std::string> command = app->command;
    command.emplace_back("--page=background");
    run(*app, command);
  }

  void choose_picture() {
    // TRANSLATORS: the kinds of files in a file chooser; keep what is in the brackets
    const char *file = n_file_chooser(_("Picture as the background"),
                                      _("Pictures (*.{png,jpg,jpeg,gif,bmp,svg})"),
                                      style_.picture.empty() ? nullptr : style_.picture.c_str());
    if (!file || !running) return;
    std::error_code error;
    const fs::path path = fs::absolute(file, error);
    if (!error) settings_.set(kWallpaper, path.string());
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
  std::optional<fs::path> folder_;
  Places places_{config_file("desktop.conf")};
  fs::file_time_type time_{};
  std::array<int, 4> area_{};
  bool had_folder_ = false, icons_ = true, styles_known_ = false;
  WallpaperStyle style_;
  const Screen *shown_on_ = nullptr;  // which one has the entries
  std::vector<std::unique_ptr<Screen>> screens_;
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
                   "Shows the wallpaper and the files on the desktop.\n\n"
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
  constexpr double kForever = 1e20;
  while (nde::running) Ntk::wait(kForever);
  return 0;
}
