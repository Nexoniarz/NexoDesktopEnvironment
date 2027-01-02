// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/Ntk.H>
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

// For scripts: the result alone, and radians, as in other programs without a window.
int calculate(const char *text) {
  try {
    const nexo::Real value = nexo::Expression(text, nexo::locale_has_comma()).value({}, nexo::Angle::Radians);
    std::printf("%s\n", value.text(nexo::locale_has_comma() ? ',' : '.').c_str());
    return 0;
  } catch (const nexo::CalcError &error) {
    std::fprintf(stderr, "nexo-calculator: %s\n", nexo::error_text(error).c_str());
    return 1;
  }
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
      std::printf("nexo-calculator %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-calculator [OPTION]\n"
                   "Calculates, draws graphs and converts units.\n\n"
                   "  --evaluate TEXT  print the result of this, with angles in radians\n"
                   "  --version        show the version and exit\n"
                   "  --help           show this help and exit\n"),
                 stdout);
      return 0;
    }
    if (arg == "--evaluate" && argc > 2) return calculate(argv[2]);
    std::fprintf(stderr, _("nexo-calculator: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-calculator: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Calculator");
  nexo::CalculatorWindow window;
  window.show();
  return Ntk::run();
}
