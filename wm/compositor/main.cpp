// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <clocale>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>

#include "compositor.hpp"
#include "i18n.hpp"

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nexowm", NEXOWM_LOCALE_DIR);
  bind_textdomain_codeset("nexowm", "UTF-8");
  textdomain("nexowm");

  constexpr int kUsageError = 2;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-compositor %s\n", NEXOWM_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-compositor [OPTION]\n"
                   "Shadows, round corners and see-through windows.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-compositor: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }
  try {
    nexowm::X11 x(nullptr);
    nexowm::Compositor compositor(x);
    if (compositor.run()) return 0;
    std::fputs("nexo-compositor: lost the connection to the X server\n", stderr);
    return 1;
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-compositor: %s\n", error.what());
    return 0;  // the desktop works without it, and trying again wouldn't help
  }
}
