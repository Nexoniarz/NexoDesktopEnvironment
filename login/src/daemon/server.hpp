// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// An X server that only those with its cookie can use. The login screen and
// each session have one of their own, so nothing of one is left for the other.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <string>

#include "config.hpp"

namespace nexo {

class XServer {
 public:
  // Waits until it takes connections. Throws std::runtime_error if it doesn't.
  explicit XServer(const Config &config);
  ~XServer();  // ends it
  XServer(const XServer &) = delete;
  XServer &operator=(const XServer &) = delete;

  pid_t pid() const { return pid_; }
  void ended() { pid_ = -1; }  // somebody else has seen it end
  const std::string &display() const { return display_; }

  // The cookie, for this user alone. Throws std::system_error.
  std::filesystem::path cookie_for(uid_t user, gid_t group);

 private:
  void start(const Config &config, int ready);

  std::filesystem::path folder_, own_, given_;
  std::string display_;
  std::string cookie_;
  pid_t pid_ = -1;
};

}  // namespace nexo
