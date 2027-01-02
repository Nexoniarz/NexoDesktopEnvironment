// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The programs a session consists of: starts them, and starts them again when
// they crash.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace nde {

class Parts {
 public:
  using Clock = std::chrono::steady_clock;

  explicit Parts(Clock::duration patience) : patience_(patience) {}  // with those that are silent; 0: forever
  Parts(const Parts &) = delete;
  Parts &operator=(const Parts &) = delete;
  ~Parts();

  // One without which the session can't go on is vital.
  void start(const std::string &command, bool vital);
  enum class Outcome { GoesOn, LogOut, Hopeless };
  // After SIGCHLD. When a vital one can't be kept running, the user is asked (rescue.hpp).
  Outcome look_after(Clock::time_point now);
  // Ends those that have told of themselves (alive.hpp) and are silent for too long. look_after() starts
  // them again, as if they had crashed.
  void end_hung(Clock::time_point now);
  // Everybody was held up, such as by sleep or by a program that had the X server for itself: they begin anew.
  void forgive(Clock::time_point now);
  // Starts again those whose programs were replaced by an update, one after the other.
  void renew();
  // Asks all to end, the last started first, and makes sure of it.
  void stop();

 private:
  struct Part {
    std::string command;
    bool vital = false;
    pid_t pid = 0;  // 0: it doesn't run
    std::deque<Clock::time_point> crashes;
    int alive = -1;                         // where it tells that it isn't stuck
    std::optional<Clock::time_point> heard;  // nothing: it never has
    bool hung = false;                      // it was ended for that
    std::string program, seen;  // which one runs, and which was there at the last look
  };
  void run(Part &part);
  void ask_the_user();
  Outcome answer(int status);
  static void listen(Part &part, Clock::time_point now);
  static void end(Part &part, Clock::time_point latest);  // it was asked to already

  std::vector<Part> parts_;
  Part rescue_;  // runs while the user is asked
  const Clock::duration patience_;
};

}  // namespace nde
