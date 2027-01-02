// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "parts.hpp"

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <ranges>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace nde {

namespace {

// One that crashes this often will crash again.
constexpr std::size_t kMostCrashes = 5;
constexpr auto kCrashesWithin = std::chrono::minutes(1);
constexpr auto kTimeToEnd = std::chrono::seconds(3);
constexpr int kNotFound = 127;  // as shells have it

// What was copied would be gone with it.
constexpr std::string_view kStays = "nexo-clipboard";

// The file that would be started now, and when it was written; "" if there is none.
std::string program_of(const std::string &command) {
  namespace fs = std::filesystem;
  const char *const path = std::getenv("PATH");
  std::istringstream folders(path ? path : "");
  for (std::string folder; std::getline(folders, folder, ':');) {
    std::error_code error;
    const fs::path file = fs::canonical(fs::path(folder) / command, error);
    if (error || access(file.c_str(), X_OK) != 0) continue;
    const auto written = fs::last_write_time(file, error);
    if (!error) return file.string() + " " + std::to_string(written.time_since_epoch().count());
  }
  return {};
}

}  // namespace

void Parts::start(const std::string &command, bool vital) {
  run(parts_.emplace_back(Part{.command = command, .vital = vital, .pid = 0, .crashes = {}, .program = {}, .seen = {}}));
}

void Parts::run(Part &part) {
  part.program = part.seen = program_of(part.command);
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
  const auto latest = Clock::now() + kTimeToEnd;
  for (Part &part : std::views::reverse(parts_)) end(part, latest);
}

void Parts::end(Part &part, Clock::time_point latest) {
  while (part.pid > 0) {
    const pid_t ended = waitpid(part.pid, nullptr, WNOHANG);
    if (ended == part.pid || (ended < 0 && errno != EINTR)) {
      part.pid = 0;
    } else if (Clock::now() < latest) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } else {
      kill(part.pid, SIGKILL);
      while (waitpid(part.pid, nullptr, 0) < 0 && errno == EINTR) {}
      part.pid = 0;
    }
  }
}

void Parts::renew() {
  for (Part &part : parts_) {
    if (part.pid == 0 || part.command == kStays) continue;
    std::string now = program_of(part.command);
    // Twice the same: the update isn't in the middle of writing it.
    const bool ready = !now.empty() && now != part.program && now == part.seen;
    part.seen = std::move(now);
    if (!ready) continue;
    std::fprintf(stderr, "nexo-session: %s was updated, so it starts again\n", part.command.c_str());
    kill(part.pid, SIGTERM);
    end(part, Clock::now() + kTimeToEnd);
    run(part);
  }
}

}  // namespace nde
