// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// polkit's helper: it has the rights to check a password, and tells polkit itself how that went.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "words.hpp"

namespace nde {

class Helper {
 public:
  // `heard` gets each word from the event loop; the last is Success or Failure, which may delete
  // this. Failure comes once too if there is no helper.
  Helper(const std::vector<std::string> &places, const std::string &user, const std::string &cookie,
         std::function<void(const Word &)> heard);
  ~Helper();
  Helper(const Helper &) = delete;
  Helper &operator=(const Helper &) = delete;

  bool there() const { return fd_ >= 0; }
  void answer(std::string secret);

  // Where it can be: a socket, or a program.
  static std::vector<std::string> usual_places();

 private:
  bool write(const std::string &text) const;
  void read();
  static void on_readable(int fd, void *self);
  static void on_missing(void *self);

  std::function<void(const Word &)> heard_;
  int fd_ = -1;
  std::string got_;
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

}  // namespace nde
