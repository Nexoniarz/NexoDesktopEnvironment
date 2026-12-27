// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The programs a session consists of: starts them, and starts them again when
// they crash.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <deque>
#include <string>
#include <vector>

namespace nde {

class Parts {
 public:
  using Clock = std::chrono::steady_clock;

  // One without which the session can't go on is vital.
  void start(const std::string &command, bool vital);
  // After SIGCHLD. False when a vital one can't be kept running.
  bool look_after(Clock::time_point now);
  // Asks all to end, the last started first, and makes sure of it.
  void stop();

 private:
  struct Part {
    std::string command;
    bool vital = false;
    pid_t pid = 0;  // 0: it doesn't run
    std::deque<Clock::time_point> crashes;
  };
  void run(Part &part);

  std::vector<Part> parts_;
};

}  // namespace nde
