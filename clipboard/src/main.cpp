// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Keeps what was copied when its program ends.
#include <poll.h>
#include <signal.h>

#include <cerrno>
#include <clocale>
#include <cstdio>
#include <string_view>

#include "i18n.hpp"
#include "keeper.hpp"

namespace {

volatile sig_atomic_t quit = 0;
void on_signal(int) { quit = 1; }

// They come only while we wait, so none is missed. `waiting` gets the mask for that.
bool catch_signals(sigset_t &waiting) {
  sigset_t blocked;
  sigemptyset(&blocked);
  struct sigaction action {};
  action.sa_handler = on_signal;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP}) {
    sigaddset(&blocked, number);
    if (sigaction(number, &action, nullptr) != 0) return false;
  }
  return sigprocmask(SIG_BLOCK, &blocked, &waiting) == 0;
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
      std::printf("nexo-clipboard %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-clipboard [OPTION]\n"
                   "Keeps what was copied when the program it is from ends.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-clipboard: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  sigset_t waiting;
  if (!catch_signals(waiting)) {
    std::perror("nexo-clipboard: signals");
    return 1;
  }
  nde::Keeper keeper;
  if (!keeper.ok()) {
    std::fputs(_("nexo-clipboard: there is no X server\n"), stderr);
    return 1;
  }
  if (!keeper.is_manager()) std::fputs("nexo-clipboard: another program keeps the clipboard, or XFixes is missing\n", stderr);
  while (!quit && keeper.ok() && keeper.is_manager()) {
    keeper.work();
    pollfd fd{keeper.fd(), POLLIN, 0};
    const int left = keeper.time_to_wait();
    constexpr int kSecond = 1000;
    constexpr long kMillisecond = 1'000'000;
    const timespec limit{left / kSecond, left % kSecond * kMillisecond};
    if (ppoll(&fd, 1, left < 0 ? nullptr : &limit, &waiting) < 0 && errno != EINTR) {
      std::perror("nexo-clipboard: poll");
      return 1;
    }
  }
  return 0;
}
