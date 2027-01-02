// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Shows the screensaver until somebody is back. nexo-lock-watch starts it; the locked
// screen shows the same one by itself.
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <string>
#include <string_view>

#include "apps.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "quit_signals.hpp"
#include "savers.hpp"
#include "scenes.hpp"
#include "x11.hpp"

namespace {

nde::Savers *the_savers = nullptr;
bool running = true;

int dispatch(int event, N_Window *window) {
  if (the_savers && the_savers->is_somebody(event)) {
    running = false;
    return 1;
  }
  return Ntk::handle_(event, window);
}

// So that what wakes the screen doesn't get to a program. A menu that is open has the
// keyboard already; then it is no time for a screensaver.
bool take_input(N_Window *window) {
  const Window us = n_xid(window);
  constexpr unsigned kEvents = ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask;
  if (XGrabKeyboard(n_display, us, True, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) return false;
  return XGrabPointer(n_display, us, True, kEvents, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess;
}

int show_list() {
  for (const std::string_view id : nde::kScenes) std::printf("%s\t%s\n", std::string(id).c_str(), nde::scene_label(std::string(id)).c_str());
  for (const auto &savers : {nde::savers_in(nde::own_savers()), nde::xscreensavers(nde::data_folders())})
    for (const nde::Saver &saver : savers) std::printf("%s\t%s\n", saver.id.c_str(), saver.name.c_str());
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");
  constexpr int kUsageError = 2;
  nde::SaverSettings settings = nde::read_saver_settings(nde::config_file("settings.conf"));
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    constexpr std::string_view kStyle = "--style=";
    if (arg == "--version") return std::printf("nexo-screensaver %s\n", NDE_VERSION) < 0;
    if (arg == "--list") return show_list();
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-screensaver [OPTION]\n"
                   "Shows the screensaver until somebody presses a key or moves the mouse.\n\n"
                   "  --style=NAME   this one, and not the one of the settings\n"
                   "  --list         show the names of all that there are and exit\n"
                   "  --version      show the version and exit\n"
                   "  --help         show this help and exit\n"), stdout);
      return 0;
    }
    if (!arg.starts_with(kStyle)) {
      std::fprintf(stderr, _("nexo-screensaver: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
    settings.id = arg.substr(kStyle.size());
  }
  if (settings.id.empty()) return 0;
  if (nde::X11 x; !x.ok()) {
    std::fputs("nexo-screensaver: there is no X server\n", stderr);
    return 1;
  }
  if (!nde::on_quit_signals([] { running = false; })) std::fputs("nexo-screensaver: cannot set up signals\n", stderr);
  nde::Savers savers;
  savers.show(nde::saver_by_id(settings.id), settings.pictures, nullptr);
  if (!savers.shown()) return 1;
  savers.first()->wait_for_expose();
  if (!take_input(savers.first())) return 0;
  the_savers = &savers;
  Ntk::event_dispatch(dispatch);
  Ntk::add_handler([](int event) {
    if (event == NTK_SCREEN_CONFIGURATION_CHANGED) running = false;  // somebody has plugged in a monitor
    return 0;
  });
  while (running) Ntk::wait();
  Ntk::event_dispatch(nullptr);
  the_savers = nullptr;
  return 0;
}
