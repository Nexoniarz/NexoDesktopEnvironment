// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Keeps the places where people log in and work: one at first, and more of
// them when somebody else wants to log in while others stay.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <deque>
#include <optional>
#include <vector>

#include "channel.hpp"
#include "config.hpp"
#include "place.hpp"

namespace nexo {

class Supervisor {
 public:
  explicit Supervisor(Config config) : config_(std::move(config)) {}
  ~Supervisor();  // ends all sessions
  Supervisor(const Supervisor &) = delete;
  Supervisor &operator=(const Supervisor &) = delete;

  // Throws Quit when told to end, and std::exception when nothing works.
  void run();

 private:
  struct Place {
    pid_t pid = -1;
    int terminal = 0;
    Channel channel;
    std::optional<uid_t> user;  // none: it shows the login screen
  };
  struct Client {
    Channel channel;
    uid_t user = 0;
    bool locked = false;  // a locked screen, which hears when its user is back
  };

  void prepare_folders() const;
  void slow_down(PlaceEnd how);
  bool open_place(bool automatic);
  std::optional<int> free_terminal() const;
  void reap();
  void place_ended(PlaceEnd how);
  void hear_place(std::size_t index);
  void take_client();
  bool hear_client(Client &client);  // false: it is gone
  bool let_another_in(uid_t user);
  void show(const Place &place) const;
  bool is_shown(const Place &place) const;
  Place *place_of(uid_t user);
  Place *login_screen();

  const Config config_;
  Channel door_;
  std::vector<Place> places_;
  std::vector<Client> clients_;
  std::deque<std::chrono::steady_clock::time_point> rounds_;
  bool automatic_ = false;  // whether the newest place was to come up without a login screen
};

}  // namespace nexo
