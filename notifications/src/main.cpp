// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string_view>

#include "bus.hpp"
#include "center.hpp"
#include "missed_bus.hpp"
#include "i18n.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "settings_client.hpp"

namespace {

bool running = true;

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  bool replace = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--replace") {
      replace = true;
    } else if (arg == "--version") {
      std::printf("nexo-notify %s\n", NDE_VERSION);
      return 0;
    } else if (arg == "--help") {
      std::fputs(_("Usage: nexo-notify [OPTION]...\n"
                   "Shows the notifications of the Nexo Desktop Environment.\n\n"
                   "  --replace    take over from the running notification program\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    } else {
      std::fprintf(stderr, _("nexo-notify: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }

  // White whatever the theme, unless the user has chosen one for NTK.
  if (!std::getenv("NTK_RELIEF_THEME")) N_Relief::theme(RELIEF_LIGHT);
  n_register_images();
  n_open_display();
  if (!nde::on_quit_signals([] { running = false; })) {
    std::fputs("nexo-notify: cannot set up signals\n", stderr);
    return 1;
  }
  nde::be_a_part_of_the_session("nexo-notify");
  try {
    nde::Center center;
    nde::Bus bus(
        {.notify = [&](nde::Notification n, std::uint32_t replaces) {
           return center.notify(std::move(n), replaces);
         },
         .close = [&](std::uint32_t id) { return center.close(id, nde::CloseReason::Closed); },
         .lost = [] { running = false; }},
        replace);
    nde::MissedBus missed({.list = [&] { return center.missed(); },
                           .open = [&](std::uint32_t id, std::uint32_t time) { return center.open_missed(id, time); },
                           .forget = [&](std::uint32_t id) { center.forget(id); },
                           .clear = [&] { center.forget_all(); }});
    center.connect(&bus, &missed);
    const nde::SettingsClient settings([&] {
      if (settings.available()) center.mute(nde::read_muted(settings.text(nde::kMutedPrograms)));
      center.quiet(settings.on(nde::kDoNotDisturb));
    });
    constexpr double kForever = 1e20;
    while (running) Ntk::wait(kForever);
    center.connect(nullptr, nullptr);
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-notify: %s\n", error.what());
    return 1;
  }
  return 0;
}
