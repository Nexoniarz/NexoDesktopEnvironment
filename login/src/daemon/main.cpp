// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The login manager: shows the login screen, lets people in, and shows it
// again when they are gone. It has no graphics itself, as it runs as root.
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <clocale>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config.hpp"
#include "i18n.hpp"
#include "signals.hpp"
#include "supervisor.hpp"

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain(NDE_TEXT_DOMAIN, NEXO_LOCALE_DIR);
  constexpr int kUsageError = 2;
  std::string file = NEXO_CONFIG_FILE;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--config" && i + 1 < argc) {
      file = argv[++i];
    } else if (arg == "--version") {
      std::printf("nexo-login %s\n", NEXO_LOGIN_VERSION);
      return 0;
    } else if (arg == "--help") {
      std::fputs(_("Usage: nexo-login [OPTION]...\n"
                   "The login manager of the Nexo Desktop Environment. The system starts it.\n\n"
                   "  --config FILE  read FILE instead of the usual settings\n"
                   "  --version      show the version and exit\n"
                   "  --help         show this help and exit\n"),
                 stdout);
      return 0;
    } else {
      std::fprintf(stderr, _("nexo-login: unknown or incomplete option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }
  if (geteuid() != 0) {
    std::fputs(_("nexo-login: only the system can let people in; this has to run as root\n"), stderr);
    return 1;
  }
  openlog("nexo-login", LOG_PID, LOG_AUTHPRIV);
  nexo::Config config;
  std::vector<std::string> warnings;
  if (!nexo::read_config(file, config, warnings)) nexo::log_line("no settings in " + file + ", so all is as usual");
  for (const std::string &warning : warnings) nexo::log_line(file + ": " + warning);
  umask(022);
  // Files that are for us alone are made so; what we inherit isn't for sessions.
  try {
    nexo::install_signals();
    nexo::Supervisor(std::move(config)).run();
  } catch (const nexo::Quit &) {
    return 0;
  } catch (const std::exception &error) {
    nexo::log_line(error.what());
    return 1;
  }
}
