// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "launch.hpp"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

namespace nde {

int launch(const std::vector<std::string> &command, const std::string &folder) {
  if (command.empty()) return EINVAL;
  // All memory before fork(): afterwards only a few functions are safe.
  std::vector<char *> argv;
  for (const std::string &word : command) argv.push_back(const_cast<char *>(word.c_str()));
  argv.push_back(nullptr);

  int result[2];  // closed by a successful exec, else carries errno
  if (pipe(result) != 0) return errno;
  if (fcntl(result[1], F_SETFD, FD_CLOEXEC) == -1) {
    const int error = errno;
    close(result[0]);
    close(result[1]);
    return error;
  }
  const pid_t child = fork();
  if (child == 0) {
    close(result[0]);
    setsid();
    // The second fork gives the program to init, so nobody has to wait for it.
    const pid_t grandchild = fork();
    if (grandchild > 0) _exit(0);
    if (grandchild == 0) {
      if (!folder.empty() && chdir(folder.c_str()) != 0) { /* start it here, then */ }
      execvp(argv[0], argv.data());
    }
    const int error = errno;
    [[maybe_unused]] const ssize_t written = write(result[1], &error, sizeof(error));
    _exit(127);
  }
  int error = child < 0 ? errno : 0;
  close(result[1]);
  if (child > 0) {
    ssize_t n;
    int reported = 0;
    do n = read(result[0], &reported, sizeof(reported));
    while (n < 0 && errno == EINTR);
    if (n == sizeof(reported)) error = reported;
    while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
  }
  close(result[0]);
  return error;
}

}  // namespace nde
