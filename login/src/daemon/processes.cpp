// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "processes.hpp"

#include <grp.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <thread>
#include <utility>

namespace nexo {

std::vector<char *> pointers(std::vector<std::string> &words) {
  std::vector<char *> out;
  out.reserve(words.size() + 1);
  for (std::string &word : words) out.push_back(word.data());
  out.push_back(nullptr);
  return out;
}

void default_signals() noexcept {
  for (const int number : {SIGPIPE, SIGCHLD, SIGTERM, SIGINT, SIGHUP, SIGUSR1}) signal(number, SIG_DFL);
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, nullptr);
}

pid_t fork_plain() noexcept {
  sigset_t all, before;
  sigfillset(&all);
  sigprocmask(SIG_SETMASK, &all, &before);
  const pid_t child = fork();
  if (child == 0) default_signals();
  else sigprocmask(SIG_SETMASK, &before, nullptr);
  return child;
}

void stop_process(pid_t &pid) noexcept {
  if (pid <= 0) return;
  const pid_t child = std::exchange(pid, -1);
  kill(child, SIGTERM);
  constexpr auto kPatience = std::chrono::seconds(10);
  const auto until = std::chrono::steady_clock::now() + kPatience;
  while (true) {
    const pid_t ended = waitpid(child, nullptr, WNOHANG);
    if (ended == child || (ended < 0 && errno != EINTR)) return;
    if (std::chrono::steady_clock::now() > until) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  kill(child, SIGKILL);
  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
}

bool become(const std::string &name, uid_t user, gid_t group) noexcept {
  return initgroups(name.c_str(), group) == 0 && drop_to(user, group);
}

bool drop_to(uid_t user, gid_t group) noexcept {
  if (setgid(group) != 0 || setuid(user) != 0) return false;
  // Who can come back never left.
  return getuid() == user && geteuid() == user && getgid() == group && getegid() == group && (user == 0 || setuid(0) != 0);
}

}  // namespace nexo
