// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A program with a terminal of its own.
#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace nexo {

class Child {
 public:
  struct Size {
    int columns = 80, rows = 24, width = 0, height = 0;  // the last two in pixels
  };
  struct Command {
    std::vector<std::string> words;
    bool login = false;  // tells a shell that it is the first one, by a "-" before its name
  };
  // `got` and `ended` are called by a thread of its own: `got` with all that
  // was written, `ended` once, after the last of it.
  Child(const Command &command, const std::string &folder, Size size,
        std::function<void(std::string_view)> got, std::function<void()> ended);
  ~Child();  // closes the terminal, which ends the program
  Child(const Child &) = delete;
  Child &operator=(const Child &) = delete;

  void send(std::string_view bytes);  // from any thread; never waits
  void resize(Size size);
  bool busy() const;  // the shell runs something
  bool at_prompt() const { return is_shell_ && !busy(); }
  std::string folder() const;  // where the program is; "" if the system doesn't tell

 private:
  struct Pipe;  // stays until everybody who writes to it has gone
  void run();
  bool write_some();

  int terminal_ = -1;
  pid_t pid_ = -1;
  bool is_shell_ = false;  // and no program of the user's choice
  std::shared_ptr<Pipe> wake_;
  std::function<void(std::string_view)> got_;
  std::function<void()> ended_;
  std::mutex mutex_;     // for:
  std::string to_send_;
  std::thread thread_;
};

// The user's shell.
std::string shell();

}  // namespace nexo
