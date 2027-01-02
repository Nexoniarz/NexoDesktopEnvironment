// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Which programs have a camera open. The kernel only tells by the open files
// of the user's own programs, in /proc; without that nothing is claimed.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace nde {

class Camera {
 public:
  explicit Camera(std::function<void()> changed);
  ~Camera();
  Camera(const Camera &) = delete;
  Camera &operator=(const Camera &) = delete;

  bool available() const { return available_; }  // there is one, and we can tell
  const std::vector<std::string> &users() const { return users_; }  // names of programs

 private:
  void look();
  static void on_time(void *self);

  std::function<void()> changed_;
  std::filesystem::path devices_;
  bool available_ = false;
  std::vector<std::string> users_;
};

}  // namespace nde
