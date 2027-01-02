// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The desktop's part of xdg-desktop-portal, for programs from Flatpak and others.
#include <NTK/N_Shared_Image.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string_view>

#include "i18n.hpp"
#include "portal.hpp"
#include "quit_signals.hpp"

namespace {
bool running = true;

void quit() {
  running = false;
  while (N_Window *window = Ntk::first_window()) window->hide();  // questions have loops of their own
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
      std::printf("nexo-portal %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-portal [OPTION]\n"
                   "Shows file windows for other programs and tells them the look of the desktop.\n"
                   "xdg-desktop-portal starts it when it is needed.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-portal: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  // The portal waits for our answer now: asking it for the look would keep both waiting.
  setenv("NTK_RELIEF_FOLLOW_SYSTEM", "0", 1);
  n_register_images();
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-portal: cannot set up signals\n", stderr);
    return 1;
  }
  try {
    nde::Portal portal(quit);
    constexpr double kForever = 1e20;
    while (running) {
      Ntk::wait(kForever);
      portal.work();
    }
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-portal: %s\n", error.what());
    return 1;
  }
  return 0;
}
