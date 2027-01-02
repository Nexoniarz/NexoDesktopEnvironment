// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How a part of the desktop tells nexo-session that it isn't stuck: from its
// event loop it sends a byte now and then. One that has sent some and goes
// silent hangs, and is started again. Without the toolkit, as the window manager uses it too.
#pragma once

#include <chrono>

namespace nde {

// Set for each part: the number of its end of a socket, and whether it hung the last time.
constexpr const char *kAliveSocket = "NEXO_ALIVE_SOCKET";
constexpr const char *kHungBefore = "NEXO_HUNG_BEFORE";
constexpr std::chrono::milliseconds kAliveEvery{2000};

class SignOfLife {
 public:
  using Clock = std::chrono::steady_clock;

  SignOfLife();  // takes what is set out of the environment, so that programs it starts don't have it
  ~SignOfLife();
  SignOfLife(const SignOfLife &) = delete;
  SignOfLife &operator=(const SignOfLife &) = delete;

  bool wanted() const { return socket_ >= 0; }
  void give();  // if it is time to
  // For poll(): not longer than until the next one. `milliseconds` as poll() has them, -1 is forever.
  int wait_at_most(int milliseconds) const;

 private:
  int socket_ = -1;
  Clock::time_point next_ = Clock::now();
};

}  // namespace nde
