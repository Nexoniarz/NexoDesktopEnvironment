// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The process that lets somebody in: it asks PAM about them, opens their
// session and stays until that ends, as PAM wants it from one process.
#pragma once

#include <sys/types.h>

#include <string>
#include <vector>

#include "channel.hpp"

namespace nexo {

struct Entrance {
  std::string service, user;
  bool ask = true;  // for a password; otherwise PAM only says whether they may come in
  std::string terminal, seat;
  bool greeter = false;  // it is our own login screen, and no person
  std::string path;
};

// What the session is, once PAM has agreed.
struct Start {
  std::string display, cookie_file;
  std::string session;   // its ID
  std::string desktops;  // XDG_CURRENT_DESKTOP, as "One:Two"
  std::string channel;   // the number of a file descriptor for the greeter, or ""
  std::vector<std::string> command;

  std::string to_text() const;
  static Start from_text(const std::string &text);
};

class Worker {
 public:
  // Starts it. `passed` stays open in the session's program (for the greeter); -1: nothing.
  Worker(const Entrance &entrance, int passed = -1);
  ~Worker();  // ends the session
  Worker(const Worker &) = delete;
  Worker &operator=(const Worker &) = delete;

  pid_t pid() const { return pid_; }
  void ended() { pid_ = -1; }
  Channel &channel() { return channel_; }

 private:
  Channel channel_;
  pid_t pid_ = -1;
};

}  // namespace nexo
