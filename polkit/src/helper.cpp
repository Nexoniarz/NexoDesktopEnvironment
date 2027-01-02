// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "helper.hpp"

#include <NTK/Ntk.H>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <utility>

#include "secret.hpp"

extern char **environ;

namespace nde {

namespace {

constexpr std::size_t kLongestLine = 64 * 1024;

int connect_to(const std::string &path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.size() >= sizeof address.sun_path) return -1;
  std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  // SAFETY of the cast: the way of the socket functions; the family says what it is.
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 ||
      connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

// The program talks through what it is started with. Nobody waits for its end: main() has said
// that children go away by themselves.
int start(const std::string &path, const std::string &user) {
  std::array<int, 2> ends{};
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends.data()) != 0) return -1;
  for (const int fd : ends) fcntl(fd, F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t actions;
  int error = posix_spawn_file_actions_init(&actions);
  if (error == 0) {
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    std::string program = path, name = user;
    std::array<char *, 3> arguments{program.data(), name.data(), nullptr};
    pid_t child = -1;
    error = posix_spawn(&child, path.c_str(), &actions, nullptr, arguments.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
  }
  close(ends[1]);
  if (error == 0) return ends[0];
  close(ends[0]);
  return -1;
}

}  // namespace

std::vector<std::string> Helper::usual_places() {
  std::vector<std::string> places;
  if (*NDE_POLKIT_HELPER) places.emplace_back(NDE_POLKIT_HELPER);
  for (const char *place :
       {"/run/polkit/agent-helper.socket", "/run/wrappers/bin/polkit-agent-helper-1", "/usr/lib/polkit-1/polkit-agent-helper-1",
        "/usr/libexec/polkit-agent-helper-1", "/usr/lib/policykit-1/polkit-agent-helper-1",
        "/usr/local/lib/polkit-1/polkit-agent-helper-1", "/usr/local/libexec/polkit-agent-helper-1",
        "/usr/pkg/libexec/polkit-agent-helper-1"})
    places.emplace_back(place);
  return places;
}

Helper::Helper(const std::vector<std::string> &places, const std::string &user, const std::string &cookie,
               std::function<void(const Word &)> heard)
    : heard_(std::move(heard)) {
  for (const std::string &place : places) {
    struct stat is {};
    if (stat(place.c_str(), &is) != 0) continue;
    const bool socket = S_ISSOCK(is.st_mode);
    fd_ = socket ? connect_to(place) : start(place, user);
    if (fd_ >= 0 && write((socket ? user + "\n" : "") + cookie + "\n")) break;
    std::fprintf(stderr, "nexo-polkit-agent: no answer from %s\n", place.c_str());
    if (fd_ >= 0) close(std::exchange(fd_, -1));
  }
  if (fd_ >= 0) Ntk::add_fd(fd_, NTK_READ, on_readable, this);
  else Ntk::add_timeout(0, on_missing, this);
}

Helper::~Helper() {
  Ntk::remove_timeout(on_missing, this);
  if (fd_ < 0) return;
  Ntk::remove_fd(fd_);
  close(fd_);  // it ends when nobody listens
}

bool Helper::write(const std::string &text) const {
  std::size_t done = 0;
  while (done < text.size()) {
    // It may have ended: that is an error here, not a signal.
    const ssize_t count = send(fd_, text.data() + done, text.size() - done, MSG_NOSIGNAL);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) return false;
    done += static_cast<std::size_t>(count);
  }
  return true;
}

void Helper::answer(std::string secret) {
  secret += '\n';
  if (fd_ >= 0) write(secret);  // if that fails, reading does too, and says so
  wipe(secret);
}

void Helper::on_readable(int, void *self) { static_cast<Helper *>(self)->read(); }

void Helper::on_missing(void *self) { static_cast<Helper *>(self)->heard_({}); }

void Helper::read() {
  std::array<char, 4096> part{};
  const ssize_t count = recv(fd_, part.data(), part.size(), 0);
  if (count < 0 && errno == EINTR) return;
  const std::weak_ptr<int> alive = alive_;
  const auto say = [this, &alive](const Word &word) {
    const bool last = word.kind == Word::Kind::Success || word.kind == Word::Kind::Failure;
    if (last) {
      Ntk::remove_fd(fd_);
      close(std::exchange(fd_, -1));
    }
    const auto heard = heard_;  // it may delete us
    heard(word);
    return !last && !alive.expired();
  };
  if (count <= 0) {
    say({});
    return;
  }
  got_.append(part.data(), static_cast<std::size_t>(count));
  for (std::size_t end = got_.find('\n'); end != std::string::npos; end = got_.find('\n')) {
    const Word word = read_word(std::string_view(got_).substr(0, end));
    got_.erase(0, end + 1);
    if (!say(word)) return;
  }
  if (got_.size() > kLongestLine) say({});
}

}  // namespace nde
