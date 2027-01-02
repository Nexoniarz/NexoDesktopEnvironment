// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Asks for a password when a program needs more rights, for polkit.
#include <NTK/Ntk.H>
#include <signal.h>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

#include "agent.hpp"
#include "i18n.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "settings_client.hpp"

namespace {

bool running = true;
nde::Agent *agent = nullptr;

void quit() {
  running = false;
  if (agent) agent->stop();
}

// Children that end go away by themselves: a helper has more rights than we have, and says how it
// went before it ends.
bool forget_children(bool forget) {
  struct sigaction action {};
  action.sa_handler = SIG_DFL;
  action.sa_flags = forget ? SA_NOCLDWAIT : 0;
  sigemptyset(&action.sa_mask);
  return sigaction(SIGCHLD, &action, nullptr) == 0;
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  std::vector<std::string> places = nde::Helper::usual_places();
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-polkit-agent %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-polkit-agent [OPTION]\n"
                   "Asks for a password when a program needs more rights.\n\n"
                   "  --helper FILE  polkit's helper: its socket, or the program polkit-agent-helper-1\n"
                   "  --version      show the version and exit\n"
                   "  --help         show this help and exit\n"),
                 stdout);
      return 0;
    }
    constexpr int kWithFile = 3;
    if (arg != "--helper" || argc != kWithFile) {
      std::fprintf(stderr, _("nexo-polkit-agent: unknown option \"%s\"\n"), argv[1]);
      return kUsageError;
    }
    places = {argv[2]};
  }

  const char *session = std::getenv("XDG_SESSION_ID");
  if (!session || !*session) {
    std::fputs("nexo-polkit-agent: no XDG_SESSION_ID, so polkit can't know whom we ask\n", stderr);
    return 0;
  }
  if (!nde::on_quit_signals(quit) || !forget_children(true)) {
    std::perror("nexo-polkit-agent: signals");
    return 1;
  }
  nde::be_a_part_of_the_session("nexo-polkit-agent");
  try {
    const nde::SettingsClient settings([] {});  // it follows the look by itself
    nde::Agent ours(session, places, quit);
    agent = &ours;
    constexpr double kForever = 1e20;
    while (running) {
      Ntk::wait(kForever);
      ours.work();
    }
    agent = nullptr;
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-polkit-agent: %s\n", error.what());
  }
  forget_children(false);  // what runs at the exit may wait for its own, as LeakSanitizer does
  return 0;  // nothing that starting it again would help
}
