// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "parts.hpp"

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ranges>
#include <thread>

namespace nde {

namespace {

// One that crashes this often will crash again.
constexpr std::size_t kMostCrashes = 5;
constexpr auto kCrashesWithin = std::chrono::minutes(1);
constexpr auto kTimeToEnd = std::chrono::seconds(3);
constexpr int kNotFound = 127;  // as shells have it

}  // namespace

void Parts::start(const std::string &command, bool vital) {
  run(parts_.emplace_back(Part{.command = command, .vital = vital, .pid = 0, .crashes = {}}));
}

void Parts::run(Part &part) {
  char *const argv[] = {part.command.data(), nullptr};
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    execvp(argv[0], argv);
    _exit(kNotFound);
  }
  if (pid < 0)
    std::fprintf(stderr, "nexo-session: cannot start %s: %s\n", part.command.c_str(),
                 std::strerror(errno));
  part.pid = std::max(pid, 0);
}

bool Parts::look_after(Clock::time_point now) {
  bool fine = true;
  for (Part &part : parts_) {
    int status = 0;
    if (part.pid == 0 || waitpid(part.pid, &status, WNOHANG) != part.pid) continue;
    part.pid = 0;
    // Ended in order, such as a window manager that another one replaces.
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) continue;
    if (WIFEXITED(status) && WEXITSTATUS(status) == kNotFound) {
      std::fprintf(stderr, "nexo-session: cannot start %s\n", part.command.c_str());
      fine = fine && !part.vital;
      continue;
    }
    if (WIFSIGNALED(status))
      std::fprintf(stderr, "nexo-session: %s ended by signal %d\n", part.command.c_str(),
                   WTERMSIG(status));
    else
      std::fprintf(stderr, "nexo-session: %s ended with %d\n", part.command.c_str(),
                   WEXITSTATUS(status));
    while (!part.crashes.empty() && now - part.crashes.front() > kCrashesWithin)
      part.crashes.pop_front();
    part.crashes.push_back(now);
    if (part.crashes.size() >= kMostCrashes) {
      std::fprintf(stderr, "nexo-session: %s keeps crashing, so it stays off\n", part.command.c_str());
      fine = fine && !part.vital;
      continue;
    }
    run(part);
  }
  return fine;
}

void Parts::stop() {
  for (Part &part : std::views::reverse(parts_))
    if (part.pid > 0) kill(part.pid, SIGTERM);
  const auto end = Clock::now() + kTimeToEnd;
  for (Part &part : std::views::reverse(parts_)) {
    while (part.pid > 0) {
      const pid_t ended = waitpid(part.pid, nullptr, WNOHANG);
      if (ended == part.pid || (ended < 0 && errno != EINTR)) {
        part.pid = 0;
      } else if (Clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      } else {
        kill(part.pid, SIGKILL);
        while (waitpid(part.pid, nullptr, 0) < 0 && errno == EINTR) {}
        part.pid = 0;
      }
    }
  }
}

}  // namespace nde
