// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A program we talk to: what it prints, and answers to what it asks. All from
// the event loop.
#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nde {

class Command {
 public:
  struct Result {
    bool worked = false;  // it ended by itself, with 0
    std::string output, errors;
  };
  // `heard` gets all it has printed so far that wasn't taken, and takes what it
  // has understood; it may be empty. `done` comes once, and may delete this.
  // A program that is slower than `patience` seconds is stopped; 0: never.
  Command(const std::vector<std::string> &command, std::function<void(std::string &)> heard,
          std::function<void(const Result &)> done, double patience = 0);
  ~Command();  // stops it
  Command(const Command &) = delete;
  Command &operator=(const Command &) = delete;

  void answer(const std::string &line);  // never shown to others, unlike arguments

 private:
  bool start(const std::vector<std::string> &command);
  void listen(bool on);
  void read_all();
  void finish();
  static void on_readable(int fd, void *self);
  static void on_end(void *self);
  static void on_late(void *self);

  std::function<void(std::string &)> heard_;
  std::function<void(const Result &)> done_;
  Result result_;
  pid_t child_ = -1;
  int input_ = -1, output_ = -1, errors_ = -1;
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

}  // namespace nde
