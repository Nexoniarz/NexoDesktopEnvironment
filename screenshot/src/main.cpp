// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Pictures of the screen: into a file, on the clipboard, and a notification.
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <charconv>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "area.hpp"
#include "clipboard.hpp"
#include "editor.hpp"
#include "grab.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "notice.hpp"
#include "output.hpp"
#include "quit_signals.hpp"
#include "settings_client.hpp"

namespace {

namespace fs = std::filesystem;

bool running = true;

using nde::What;

struct Options {
  What what = What::Screen;
  int delay = 0;  // seconds
  fs::path file;  // empty: a new one among the pictures
  bool edit = false;     // in a window, before it goes anywhere
  bool at_once = false;  // a part is taken as soon as it was drawn
  bool empty = false;    // a white picture, and not one of the screen
  fs::path old;          // a picture that there is already
};

// What the user has chosen for the keys that take pictures. The service may have to start first.
// `told`: the command says what to do with the picture.
void read_settings(Options &options, bool told, bool delay_given) {
  constexpr double kPatience = 1;  // seconds
  bool answered = false;
  const nde::SettingsClient settings([&answered] { answered = true; });
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(kPatience);
  while (running && settings.has_bus() && !answered && std::chrono::steady_clock::now() < end) Ntk::wait(kPatience / 20);
  if (!settings.available()) return;
  const std::string show = settings.text(nde::kScreenshotShow);
  if (show != "usual" && !told) options.edit = show == "always";
  options.at_once = !settings.on(nde::kScreenshotAdjust);
  if (!told && !delay_given) options.delay = settings.number(nde::kScreenshotDelay);
}

int edit(const Options &options, std::optional<nde::Shot> picture);

int take(const Options &options) {
  nde::Wishes wishes{.at_once = options.at_once};
  std::optional<nde::Shot> picture = nde::shoot(options.what, &wishes);
  if (!picture) return 1;
  if (wishes.edit) return edit(options, std::move(picture));
  const fs::path file = options.file.empty() ? nde::new_file() : options.file;
  const std::string png = nde::png_of(*picture);
  if (!nde::write_picture(file, png)) {
    std::fprintf(stderr, _("nexo-screenshot: cannot write %s\n"), file.c_str());
    return 1;
  }
  std::printf("%s\n", file.c_str());
  std::fflush(stdout);
  const nde::Notice notice(file);
  const nde::PictureClipboard clipboard(png, [] { running = false; });
  constexpr double kForever = 1e20;
  while (running && clipboard.ours()) Ntk::wait(kForever);
  return 0;
}

int edit(const Options &options) {
  nde::Wishes wishes{.at_once = options.at_once};
  return edit(options, !options.old.empty() ? nde::read_picture(options.old) : options.empty ? nde::empty_picture() : nde::shoot(options.what, &wishes));
}

int edit(const Options &options, std::optional<nde::Shot> picture) {
  if (!picture) {
    if (!options.old.empty()) std::fprintf(stderr, _("nexo-screenshot: cannot read %s\n"), options.old.c_str());
    return 1;
  }
  nde::close_menus();  // the window couldn't be clicked
  nde::Editor editor(std::move(*picture), !options.old.empty() ? options.old : options.file);
  editor.show();
  constexpr double kForever = 1e20;
  // What was copied stays there for others to paste after the window is closed.
  while (running && (editor.busy() || editor.has_clipboard())) Ntk::wait(kForever);
  return 0;
}

void print_help() {
  std::fputs(_("Usage: nexo-screenshot [OPTION]... [FILE]\n"
               "Takes a picture of the screen, for a file and the clipboard. Without an\n"
               "option it is shown in a window first, to draw on it and to cut it.\n\n"
               "  --screen          the whole screen\n"
               "  --monitor         only the monitor with the pointer\n"
               "  --window          the active window\n"
               "  --area            a part of the screen, chosen with the mouse\n"
               "  --edit            show it in the window also with other options\n"
               "  --edit=FILE       draw on a picture that there is already; FILE alone does the same\n"
               "  --new             draw on an empty picture, if there is no FILE\n"
               "  --delay=SECONDS   wait first, up to a minute\n"
               "  --output=FILE     write to FILE, not to a new one among the pictures\n"
               "  --version         show the version and exit\n"
               "  --help            show this help and exit\n"),
             stdout);
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2, kLongestDelay = 60;
  constexpr std::string_view kDelay = "--delay=", kOutput = "--output=", kEdit = "--edit=";
  Options options;
  options.edit = argc == 1;
  bool told = false, delay_given = false;  // the command says what to do with the picture; how long to wait
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    bool good = true;
    if (arg == "--screen") options.what = What::Screen;
    else if (arg == "--monitor") options.what = What::Monitor;
    else if (arg == "--window") options.what = What::Window;
    else if (arg == "--area") options.what = What::Part;
    else if (arg == "--edit") options.edit = told = true;
    else if (arg == "--new") options.edit = options.empty = told = true;
    else if (arg.starts_with(kEdit) && arg.size() > kEdit.size()) {
      options.edit = told = true;
      options.old = arg.substr(kEdit.size());
    } else if (arg.starts_with(kDelay)) {
      delay_given = true;
      const std::string_view number = arg.substr(kDelay.size());
      const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), options.delay);
      good = error == std::errc() && end == number.data() + number.size() && options.delay >= 0 && options.delay <= kLongestDelay;
    } else if (arg.starts_with(kOutput) && arg.size() > kOutput.size()) {
      options.file = arg.substr(kOutput.size());
      told = true;
    } else if (arg == "--version") {
      std::printf("nexo-screenshot %s\n", NDE_VERSION);
      return 0;
    } else if (arg == "--help") {
      print_help();
      return 0;
    } else if (!arg.empty() && !arg.starts_with('-') && options.old.empty()) {
      options.edit = told = true;
      options.old = arg;
    } else {
      good = false;
    }
    if (!good) {
      std::fprintf(stderr, _("nexo-screenshot: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }
  for (fs::path *file : {&options.file, &options.old}) {
    std::error_code error;
    if (!file->empty()) *file = fs::absolute(*file, error);
  }
  Ntk::lock();  // other threads will wake us
  n_register_images();
  n_message_hotspot(0);  // questions come in the middle, not under the mouse
  n_open_display();
  if (!nde::on_quit_signals([] { running = false; })) {
    std::fputs("nexo-screenshot: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Screenshot");
  if (!told || options.what == What::Part) read_settings(options, told, delay_given);
  if (options.delay > 0) nde::count_down(options.delay);
  return options.edit ? edit(options) : take(options);
}
