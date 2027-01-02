// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Gets a small text from the internet while the program goes on.
#pragma once

#include <NTK/N_Task.H>

#include <functional>
#include <optional>
#include <string>

namespace nde {

class Download {
 public:
  using Done = std::function<void(std::optional<std::string> text)>;  // none: it didn't work

  Download() = default;
  ~Download() { cancel(); }
  Download(const Download &) = delete;
  Download &operator=(const Download &) = delete;

  // `done` comes from the event loop, unless another one is started or this is
  // cancelled or destroyed before. Only https, or this computer itself.
  void start(std::string url, Done done);
  void cancel() { task_.cancel(); }

 private:
  N_Task task_;
};

}  // namespace nde
