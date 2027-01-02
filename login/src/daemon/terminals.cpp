// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "terminals.hpp"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#if __has_include(<linux/vt.h>)
#include <linux/vt.h>
#elif __has_include(<sys/consio.h>)
#include <sys/consio.h>
#endif

namespace nexo {

namespace {

class Console {
 public:
#if __has_include(<linux/vt.h>)
  Console() : fd_(open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC)) {}
#else
  Console() : fd_(open("/dev/ttyv0", O_RDWR | O_NOCTTY | O_CLOEXEC)) {}
#endif
  ~Console() {
    if (fd_ >= 0) close(fd_);
  }
  Console(const Console &) = delete;
  Console &operator=(const Console &) = delete;
  int fd() const { return fd_; }

 private:
  const int fd_;
};

}  // namespace

std::optional<int> shown_terminal() {
  const Console console;
  if (console.fd() < 0) return std::nullopt;
#ifdef VT_GETSTATE
  vt_stat state{};
  if (ioctl(console.fd(), VT_GETSTATE, &state) == 0) return state.v_active;
#elif defined(VT_GETACTIVE)
  int number = 0;
  if (ioctl(console.fd(), VT_GETACTIVE, &number) == 0) return number;
#endif
  return std::nullopt;
}

bool terminal_in_use([[maybe_unused]] int number) {
#ifdef VT_GETSTATE
  constexpr int kKnown = 16;  // as many bits as the kernel has for them
  const Console console;
  vt_stat state{};
  if (number > 0 && number < kKnown && console.fd() >= 0 && ioctl(console.fd(), VT_GETSTATE, &state) == 0)
    return (state.v_state >> number & 1) != 0;
#endif
  return false;
}

bool show_terminal([[maybe_unused]] int number) {
#ifdef VT_ACTIVATE
  const Console console;
  return number > 0 && console.fd() >= 0 && ioctl(console.fd(), VT_ACTIVATE, number) == 0;
#else
  return false;
#endif
}

}  // namespace nexo
