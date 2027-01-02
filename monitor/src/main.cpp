// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <string_view>

#include "i18n.hpp"
#include "icons.hpp"
#include "quit_signals.hpp"
#include "window.hpp"

namespace {

void quit() {
  while (N_Window *window = Ntk::first_window()) window->hide();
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
      std::printf("nexo-monitor %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-monitor [OPTION]\n"
                   "Shows what runs and how much it uses, and ends what hangs.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-monitor: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  Ntk::lock();  // other threads will wake us
  n_register_images();
  n_message_hotspot(0);  // questions come in the middle, not under the mouse
  N_Image::RGB_scaling(NTK_RGB_SCALING_BILINEAR);
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-monitor: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Monitor");
  nexo::MonitorWindow window;
  window.show();
  return Ntk::run();
}
