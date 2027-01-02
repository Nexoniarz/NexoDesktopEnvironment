// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "quit_signals.hpp"

#include <NTK/Ntk.H>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <initializer_list>

namespace nde {

namespace {

int signal_pipe[2] = {-1, -1};  // a signal becomes a byte that wakes the event loop
void (*quit_callback)() = nullptr;
bool quit_asked = false;

extern "C" void on_signal(int) {
  const int saved = errno;
  [[maybe_unused]] const ssize_t written = write(signal_pipe[1], "q", 1);
  errno = saved;
}

}  // namespace

bool on_quit_signals(void (*quit)()) {
  quit_callback = quit;
  if (pipe(signal_pipe) != 0) return false;
  for (const int fd : signal_pipe)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1) return false;
  struct sigaction action {};
  action.sa_handler = on_signal;
  action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP})
    if (sigaction(number, &action, nullptr) != 0) return false;
  Ntk::add_fd(signal_pipe[0], NTK_READ, [](int, void *) {
    quit_asked = true;
    // An open menu has an event loop of its own, which would go on: leave it first.
    if (N_Window *menu = Ntk::grab()) {
      Ntk::e_keysym = NTK_Escape;
      Ntk::e_length = 0;
      Ntk::handle(NTK_KEYBOARD, menu);
    }
    quit_callback();
  }, nullptr);
  return true;
}

bool asked_to_quit() { return quit_asked; }

void run_dialog(N_Window &window) {
  while (window.shown() && !quit_asked) Ntk::wait();
}

}  // namespace nde
