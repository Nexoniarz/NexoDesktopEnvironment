// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Shared_Image.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <string_view>

#include "bar.hpp"
#include "i18n.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"

namespace {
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
}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-taskbar %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-taskbar [OPTION]\n"
                   "Shows the taskbar of the Nexo Desktop Environment.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-taskbar: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  Ntk::lock();  // other threads (sound) will wake us
  n_register_images();
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-taskbar: cannot set up signals\n", stderr);
    return 1;
  }
  nde::Bar bar(quit);
  if (!bar.ok()) {
    std::fputs("nexo-taskbar: cannot connect to the X server\n", stderr);
    return 1;
  }
  bar.open();
  nde::be_a_part_of_the_session("nexo-taskbar");
  constexpr double kForever = 1e20;
  while (running) Ntk::wait(kForever);
  return 0;
}
