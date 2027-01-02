// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <unistd.h>

#include <clocale>
#include <csignal>
#include <cstdio>
#include <stdexcept>
#include <string_view>

#include "i18n.hpp"
#include "icons.hpp"
#include "quit_signals.hpp"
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
  constexpr std::string_view kFolder = "--working-directory=", kTitle = "--title=";
  nexo::Start start;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--version") {
      std::printf("nexo-terminal %s\n", NEXO_TERMINAL_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-terminal [OPTION] [-e COMMAND [ARGUMENT]...]\n"
                   "The terminal of the Nexo Desktop Environment.\n\n"
                   "  -e COMMAND...              run a command instead of the shell\n"
                   "  --working-directory=PLACE  start in this folder\n"
                   "  --title=TEXT               the title of the window\n"
                   "  --version                  show the version and exit\n"
                   "  --help                     show this help and exit\n"),
                 stdout);
      return 0;
    }
    if (arg == "-e" || arg == "-x" || arg == "--") {
      start.command.assign(argv + i + 1, argv + argc);
      // One argument with spaces is a line for the shell, as other terminals have it.
      if (start.command.size() == 1 && start.command[0].find(' ') != std::string::npos &&
          access(start.command[0].c_str(), X_OK) != 0)
        start.command = {"/bin/sh", "-c", start.command[0]};
      break;
    }
    if (arg.starts_with(kFolder)) {
      start.folder = arg.substr(kFolder.size());
    } else if (arg.starts_with(kTitle)) {
      start.title = arg.substr(kTitle.size());
    } else {
      std::fprintf(stderr, _("nexo-terminal: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }

  Ntk::lock();  // so that threads can wake us
  n_open_display();
  n_register_images();  // for a picture behind the letters
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-terminal: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Terminal");
  try {
    nexo::TerminalWindow window(std::move(start));
    window.show();
    return Ntk::run();
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-terminal: %s\n", error.what());
    return 1;
  }
}
