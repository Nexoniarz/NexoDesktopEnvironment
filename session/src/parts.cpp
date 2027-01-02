// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "parts.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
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

#include "alive.hpp"
#include "rescue.hpp"

namespace nde {

namespace {

// One that crashes this often will crash again.
constexpr std::size_t kMostCrashes = 5;
constexpr auto kCrashesWithin = std::chrono::minutes(1);
constexpr auto kHangsWithin = std::chrono::minutes(5);  // it takes a while to see that one hangs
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

Parts::~Parts() {
  for (const Part &part : parts_)
    if (part.alive >= 0) close(part.alive);
  if (rescue_.alive >= 0) close(rescue_.alive);
}

void Parts::start(const std::string &command, bool vital) {
  Part &part = parts_.emplace_back();
  part.command = command;
  part.vital = vital;
  run(part);
}

void Parts::run(Part &part) {
  part.program = part.seen = program_of(part.command);
  part.heard.reset();
  if (part.alive >= 0) close(part.alive);
  std::array<int, 2> ends{-1, -1};  // ours, and that of the part
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends.data()) != 0) std::perror("nexo-session: socketpair");
  else
    for (const int fd : ends) fcntl(fd, F_SETFD, FD_CLOEXEC);
  part.alive = ends[0];
  const bool hung = std::exchange(part.hung, false);
  const std::string socket = std::to_string(ends[1]);
  char *const argv[] = {part.command.data(), nullptr};
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    constexpr int kReplace = 1;
    if (ends[1] >= 0 && fcntl(ends[1], F_SETFD, 0) != -1) setenv(kAliveSocket, socket.c_str(), kReplace);
    if (hung) setenv(kHungBefore, "1", kReplace);
    execvp(argv[0], argv);
    _exit(kNotFound);
  }
  if (pid < 0)
    std::fprintf(stderr, "nexo-session: cannot start %s: %s\n", part.command.c_str(),
                 std::strerror(errno));
  if (ends[1] >= 0) close(ends[1]);
  part.pid = std::max(pid, 0);
}

void Parts::listen(Part &part, Clock::time_point now) {
  std::array<char, 64> bytes{};
  while (part.alive >= 0) {
    const ssize_t count = recv(part.alive, bytes.data(), bytes.size(), MSG_DONTWAIT);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) break;
    part.heard = now;
  }
}

void Parts::end_hung(Clock::time_point now) {
  if (patience_ == Clock::duration::zero()) return;
  for (Part &part : parts_) {
    if (part.pid == 0) continue;
    if (part.hung) {  // it had its time to end
      kill(part.pid, SIGKILL);
      continue;
    }
    listen(part, now);
    if (!part.heard || now - *part.heard < patience_) continue;
    std::fprintf(stderr, "nexo-session: %s doesn't answer any more, so it starts again\n", part.command.c_str());
    part.hung = true;
    kill(part.pid, SIGABRT);  // where the system keeps core files, this one shows where it was stuck
  }
}

void Parts::forgive(Clock::time_point now) {
  for (Part &part : parts_) {
    listen(part, now);
    if (part.heard) part.heard = now;
  }
}

void Parts::ask_the_user() {
  if (rescue_.pid > 0) return;
  rescue_.command = kRescue;
  run(rescue_);
}

Parts::Outcome Parts::answer(int status) {
  const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  if (code == kLogOut) return Outcome::LogOut;
  if (code != kTryAgain) return Outcome::Hopeless;  // it can't even ask
  for (Part &part : parts_) {
    if (!part.vital || part.pid > 0) continue;
    part.crashes.clear();
    run(part);
  }
  return Outcome::GoesOn;
}

Parts::Outcome Parts::look_after(Clock::time_point now) {
  if (int status = 0; rescue_.pid > 0 && waitpid(rescue_.pid, &status, WNOHANG) == rescue_.pid) {
    rescue_.pid = 0;
    if (const Outcome outcome = answer(status); outcome != Outcome::GoesOn) return outcome;
  }
  for (Part &part : parts_) {
    int status = 0;
    if (part.pid == 0 || waitpid(part.pid, &status, WNOHANG) != part.pid) continue;
    part.pid = 0;
    // Ended in order, such as a window manager that another one replaces.
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) continue;
    if (WIFEXITED(status) && WEXITSTATUS(status) == kNotFound) {
      std::fprintf(stderr, "nexo-session: cannot start %s\n", part.command.c_str());
      if (part.vital) ask_the_user();
      continue;
    }
    if (WIFSIGNALED(status))
      std::fprintf(stderr, "nexo-session: %s ended by signal %d\n", part.command.c_str(),
                   WTERMSIG(status));
    else
      std::fprintf(stderr, "nexo-session: %s ended with %d\n", part.command.c_str(),
                   WEXITSTATUS(status));
    while (!part.crashes.empty() && now - part.crashes.front() > (part.hung ? kHangsWithin : kCrashesWithin))
      part.crashes.pop_front();
    part.crashes.push_back(now);
    if (part.crashes.size() >= kMostCrashes) {
      std::fprintf(stderr, "nexo-session: %s keeps crashing, so it stays off\n", part.command.c_str());
      if (part.vital) ask_the_user();
      continue;
    }
    run(part);
  }
  return Outcome::GoesOn;
}

void Parts::stop() {
  if (rescue_.pid > 0) kill(rescue_.pid, SIGTERM);
  for (Part &part : std::views::reverse(parts_))
    if (part.pid > 0) kill(part.pid, SIGTERM);
  const auto latest = Clock::now() + kTimeToEnd;
  for (Part &part : std::views::reverse(parts_)) end(part, latest);
  end(rescue_, latest);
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
