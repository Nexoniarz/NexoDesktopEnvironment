// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "alive.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <system_error>

namespace nde {

SignOfLife::SignOfLife() {
  const char *const text = std::getenv(kAliveSocket);
  if (!text) return;
  const std::string_view number(text);
  int fd = -1;
  const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), fd);
  struct stat info {};
  const bool good = error == std::errc() && end == number.data() + number.size() && fd > STDERR_FILENO && fstat(fd, &info) == 0 && S_ISSOCK(info.st_mode);
  unsetenv(kAliveSocket);
  if (good && fcntl(fd, F_SETFD, FD_CLOEXEC) != -1) socket_ = fd;
}

SignOfLife::~SignOfLife() {
  if (socket_ >= 0) close(socket_);
}

void SignOfLife::give() {
  const auto now = Clock::now();
  if (!wanted() || now < next_) return;
  next_ = now + kAliveEvery;
  // A full socket has enough of them. Any other trouble: the session has gone.
  if (send(socket_, "a", 1, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
    close(socket_);
    socket_ = -1;
  }
}

int SignOfLife::wait_at_most(int milliseconds) const {
  if (!wanted()) return milliseconds;
  const auto left = std::max<std::chrono::milliseconds::rep>(std::chrono::ceil<std::chrono::milliseconds>(next_ - Clock::now()).count(), 0);
  return milliseconds < 0 ? static_cast<int>(left) : static_cast<int>(std::min<std::chrono::milliseconds::rep>(left, milliseconds));
}

}  // namespace nde
