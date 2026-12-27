// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string_view>

#include "bus.hpp"
#include "center.hpp"
#include "i18n.hpp"

namespace {

bool running = true;
int signal_pipe[2] = {-1, -1};  // a signal becomes a byte that wakes the event loop

extern "C" void on_signal(int) {
  const int saved = errno;
  [[maybe_unused]] const ssize_t written = write(signal_pipe[1], "q", 1);
  errno = saved;
}

bool install_signals() {
  if (pipe(signal_pipe) != 0) return false;
  for (const int fd : signal_pipe)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1) return false;
  struct sigaction action {};
  action.sa_handler = on_signal;
  action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP})
    if (sigaction(number, &action, nullptr) != 0) return false;
  Ntk::add_fd(signal_pipe[0], NTK_READ, [](int, void *) { running = false; }, nullptr);
  return true;
}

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
  if (!install_signals()) {
    std::fputs("nexo-notify: cannot set up signals\n", stderr);
    return 1;
  }
  try {
    nde::Center center;
    nde::Bus bus(
        {.notify = [&](nde::Notification n, std::uint32_t replaces) {
           return center.notify(std::move(n), replaces);
         },
         .close = [&](std::uint32_t id) { return center.close(id, nde::CloseReason::Closed); },
         .lost = [] { running = false; }},
        replace);
    center.connect(&bus);
    constexpr double kForever = 1e20;
    while (running) Ntk::wait(kForever);
    center.connect(nullptr);
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-notify: %s\n", error.what());
    return 1;
  }
  return 0;
}
