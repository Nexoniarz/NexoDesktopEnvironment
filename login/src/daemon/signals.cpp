// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "signals.hpp"

#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <string_view>
#include <system_error>

namespace nexo {

namespace {

int signal_pipe[2] = {-1, -1};  // 'c': a child has ended, 'q': quit

extern "C" void on_signal(int number) {
  const int saved = errno;
  const char what = number == SIGCHLD ? 'c' : 'q';
  [[maybe_unused]] const ssize_t written = write(signal_pipe[1], &what, 1);  // a full pipe wakes us up as well
  errno = saved;
}

void read_signals() {
  std::array<char, 64> what{};
  for (ssize_t n; (n = read(signal_pipe[0], what.data(), what.size())) > 0;)
    if (std::string_view(what.data(), static_cast<std::size_t>(n)).find('q') != std::string_view::npos) throw Quit();
}

}  // namespace

void install_signals() {
  for (int &fd : signal_pipe) {
    if (fd >= 0) close(fd);  // of the process that has forked us
    fd = -1;
  }
  if (pipe(signal_pipe) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
  for (const int fd : signal_pipe)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1)
      throw std::system_error(errno, std::generic_category(), "fcntl");
  struct sigaction action {};
  action.sa_handler = on_signal;
  action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP, SIGCHLD})
    if (sigaction(number, &action, nullptr) != 0) throw std::system_error(errno, std::generic_category(), "sigaction");
  signal(SIGPIPE, SIG_IGN);
}

void wait_for(std::vector<pollfd> &fds) {
  fds.push_back({signal_pipe[0], POLLIN, 0});
  const int ready = poll(fds.data(), static_cast<nfds_t>(fds.size()), -1);
  if (ready < 0 && errno != EINTR) throw std::system_error(errno, std::generic_category(), "poll");
  read_signals();
  fds.pop_back();
  if (ready < 0)
    for (pollfd &fd : fds) fd.revents = 0;
}

void rest(std::chrono::milliseconds time) {
  using Clock = std::chrono::steady_clock;
  const auto until = Clock::now() + time;
  for (auto left = time; left.count() > 0; left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now())) {
    pollfd signals{signal_pipe[0], POLLIN, 0};
    if (poll(&signals, 1, static_cast<int>(left.count())) < 0 && errno != EINTR)
      throw std::system_error(errno, std::generic_category(), "poll");
    read_signals();
  }
}

void log_line(const std::string &text) { std::fprintf(stderr, "nexo-login: %s\n", text.c_str()); }

}  // namespace nexo
