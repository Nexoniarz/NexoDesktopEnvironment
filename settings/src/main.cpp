// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <string_view>

#include "i18n.hpp"
#include "icons.hpp"
#include "quit_signals.hpp"
#include "system_info.hpp"
#include "window.hpp"

namespace {

void quit() {
  while (N_Window *window = Ntk::first_window()) window->hide();
}

void use_texts(const char *domain) {
  bindtextdomain(domain, NEXO_LOCALE_DIR);
  bind_textdomain_codeset(domain, "UTF-8");
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  use_texts(NDE_TEXT_DOMAIN);
  use_texts("nde");  // of what the desktop's programs share

  constexpr int kUsageError = 2;
  constexpr std::string_view kPage = "--page=";
  std::string_view page;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--version") {
      std::printf("nexo-settings %s\n", NEXO_SETTINGS_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-settings [OPTION]\n"
                   "The settings of the Nexo Desktop Environment.\n\n"
                   "  --page=PAGE  open a page: appearance, background, taskbar, weather, windows,\n"
                   "               notifications, clipboard, displays, night-light, sound, mouse, keyboard, controllers,\n"
                   "               devices, network, bluetooth, default-apps, startup or about\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    // Not in the help: this program asks itself, see system_info.hpp.
    if (arg == "--graphics-cards") return nde::print_graphics_cards();
    if (!arg.starts_with(kPage)) {
      std::fprintf(stderr, _("nexo-settings: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
    page = arg.substr(kPage.size());
  }

  N_Image::RGB_scaling(NTK_RGB_SCALING_BILINEAR);  // for pointers and small pictures
  Ntk::lock();  // other threads (sound, downloads) will wake us
  n_register_images();
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-settings: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Settings");
  nexo::SettingsWindow window(nexo::page_by_name(page), argv[0]);
  window.show();
  return Ntk::run();
}
