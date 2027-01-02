// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "command.hpp"

#include <NTK/Ntk.H>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <utility>

namespace nde {

namespace {

constexpr std::size_t kMostOutput = 4 * 1024 * 1024;  // a program that prints without end isn't kept

void close_fd(int &fd) {
  if (fd >= 0) close(std::exchange(fd, -1));
}

// Reads what is there. False when there will be no more.
bool read_some(int fd, std::string &into) {
  std::array<char, 4096> part{};
  while (true) {
    const ssize_t got = read(fd, part.data(), part.size());
    if (got < 0 && errno == EINTR) continue;
    if (got < 0) return errno == EAGAIN || errno == EWOULDBLOCK;
    if (got == 0) return false;
    if (into.size() < kMostOutput) into.append(part.data(), static_cast<std::size_t>(got));
  }
}

}  // namespace

Command::Command(const std::vector<std::string> &command, std::function<void(std::string &)> heard,
                 std::function<void(const Result &)> done, double patience)
    : heard_(std::move(heard)), done_(std::move(done)) {
  if (!start(command)) {
    Ntk::add_timeout(0, on_end, this);  // not from the constructor
    return;
  }
  listen(true);
  if (patience > 0) Ntk::add_timeout(patience, on_late, this);
}

Command::~Command() {
  listen(false);
  Ntk::remove_timeout(on_end, this);
  Ntk::remove_timeout(on_late, this);
  if (child_ > 0) {
    kill(child_, SIGKILL);  // it is ours, and has nothing to lose
    while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {}
  }
  close_fd(input_);
  close_fd(output_);
  close_fd(errors_);
}

bool Command::start(const std::vector<std::string> &command) {
  // All memory before fork(): afterwards only a few functions are safe.
  std::vector<char *> argv;
  for (const std::string &word : command) argv.push_back(const_cast<char *>(word.c_str()));
  argv.push_back(nullptr);
  // A socket for the answers: writing to a program that has ended is an error
  // there, and not a signal that ends us.
  std::array<int, 2> in{-1, -1}, out{-1, -1}, err{-1, -1};
  bool ok = socketpair(AF_UNIX, SOCK_STREAM, 0, in.data()) == 0 && pipe(out.data()) == 0 && pipe(err.data()) == 0;
  for (const int fd : {in[0], in[1], out[0], out[1], err[0], err[1]})
    if (fd >= 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == -1) ok = false;
  for (const int fd : {out[0], err[0]})
    if (fd >= 0 && fcntl(fd, F_SETFL, O_NONBLOCK) == -1) ok = false;
  if (ok) child_ = fork();
  if (child_ == 0) {
    if (dup2(in[1], STDIN_FILENO) >= 0 && dup2(out[1], STDOUT_FILENO) >= 0 && dup2(err[1], STDERR_FILENO) >= 0)
      execvp(argv[0], argv.data());
    _exit(127);
  }
  close_fd(in[1]);
  close_fd(out[1]);
  close_fd(err[1]);
  input_ = in[0];
  output_ = out[0];
  errors_ = err[0];
  return ok && child_ > 0;
}

void Command::listen(bool on) {
  for (const int fd : {output_, errors_})
    if (fd >= 0) on ? Ntk::add_fd(fd, NTK_READ, on_readable, this) : Ntk::remove_fd(fd);
}

void Command::on_readable(int, void *self) { static_cast<Command *>(self)->read_all(); }

void Command::read_all() {
  listen(false);  // `heard` may ask the user, with an event loop inside
  if (output_ >= 0 && !read_some(output_, result_.output)) close_fd(output_);
  if (errors_ >= 0 && !read_some(errors_, result_.errors)) close_fd(errors_);
  const std::weak_ptr<int> alive = alive_;
  if (heard_ && !result_.output.empty()) heard_(result_.output);
  if (alive.expired()) return;
  if (output_ < 0 && errors_ < 0) finish();
  else listen(true);
}

void Command::on_end(void *self) { static_cast<Command *>(self)->finish(); }

void Command::on_late(void *data) {
  auto *self = static_cast<Command *>(data);
  self->listen(false);
  if (self->child_ > 0) kill(self->child_, SIGKILL);
  self->finish();
}

void Command::finish() {
  Ntk::remove_timeout(on_late, this);
  if (child_ > 0) {
    int status = 0;
    while (waitpid(child_, &status, 0) < 0 && errno == EINTR) {}
    child_ = -1;
    result_.worked = WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }
  const auto done = std::exchange(done_, nullptr);
  const Result result = std::move(result_);
  if (done) done(result);
}

void Command::answer(const std::string &line) {
  const std::string text = line + "\n";
  for (std::size_t sent = 0; sent < text.size() && input_ >= 0;) {
    const ssize_t n = send(input_, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return;  // it has ended, which read_all() will see
    sent += static_cast<std::size_t>(n);
  }
}

}  // namespace nde
