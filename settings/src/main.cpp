// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <chrono>
#include <clocale>
#include <cstdio>
#include <optional>
#include <string_view>

#include "i18n.hpp"
#include "icons.hpp"
#include "overlay.hpp"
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

// Whether the overlay has the page for it. The pages are in place before it is shown, so this
// waits for the answer, but not for long: without one it is as at the beginning.
bool wants_music() {
  constexpr auto kLongest = std::chrono::seconds(1);
  bool answered = false;
  const nde::SettingsClient settings([&answered] { answered = true; });
  const auto end = std::chrono::steady_clock::now() + kLongest;
  while (!answered && settings.has_bus()) {
    const std::chrono::duration<double> left = end - std::chrono::steady_clock::now();
    if (left.count() <= 0) break;
    Ntk::wait(left.count());
  }
  return !settings.available() || settings.on(nde::kOverlayMusic);
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  use_texts(NDE_TEXT_DOMAIN);
  use_texts("nde");  // of what the desktop's programs share

  constexpr int kUsageError = 2;
  constexpr std::string_view kPage = "--page=";
  constexpr std::string_view kController = "--controller=";
  std::string_view page;
  bool overlay = false;
  std::optional<nde::PadKind> pad;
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
                   "  --overlay    from the top edge of the screen, for controllers and the arrow keys\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    // Not in the help: this program asks itself, see system_info.hpp.
    if (arg == "--graphics-cards") return nde::print_graphics_cards();
    if (arg == "--overlay") {
      overlay = true;
      continue;
    }
    if (arg.starts_with(kController)) {  // from nexo-pads: whose letters the hints have
      for (const auto &[kind, name] : nde::kPadKinds)
        if (arg.substr(kController.size()) == name) pad = kind;
      continue;
    }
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
  if (overlay) {
    nexo::Overlay above(argv[0], pad, wants_music());
    above.show();
    return Ntk::run();
  }
  nexo::SettingsWindow window(nexo::page_by_name(page), argv[0]);
  window.show();
  return Ntk::run();
}
