// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// An X server that only those with its cookie can use. The login screen and
// each session have one of their own, so nothing of one is left for the other.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "config.hpp"

namespace nexo {

// The arguments without -terminate, which systems such as NixOS give to every
// display manager: the server would end with the first program of a session
// that ends. XLibre doesn't let -noreset override it.
std::vector<std::string> lasting(const std::vector<std::string> &arguments);

// It doesn't start, or not in time.
struct NoServer : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class XServer {
 public:
  // Waits until it takes connections. Throws NoServer if it doesn't.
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
