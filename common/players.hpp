// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The programs that play music and films, and what they play (MPRIS 2).
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"

namespace nde {

struct Player {
  using Clock = std::chrono::steady_clock;

  std::string bus;             // its name there
  std::string name, entry;     // for people; its .desktop file without the ending
  std::string title, artist, album;  // only what can be shown, and not too long
  std::filesystem::path cover;       // a file on this computer, or empty
  bool playing = false, stopped = true;
  bool can_seek = false, can_play = false, can_next = false, can_previous = false;
  std::chrono::microseconds length{0};  // 0: unknown, such as of a radio

  // Where it is, as it goes on without telling.
  std::chrono::microseconds position(Clock::time_point now = Clock::now()) const;
  bool seekable() const { return can_seek && length.count() > 0; }

 private:
  friend class Players;
  std::string owner, track;  // the unique name of it; what the players call the piece
  std::chrono::microseconds at{0};
  Clock::time_point since;
  double rate = 1;
  bool loading = false, again = false;  // asked how it is, and something has changed since
};

class Players {
 public:
  explicit Players(std::function<void()> changed);
  ~Players();
  Players(const Players &) = delete;
  Players &operator=(const Players &) = delete;

  // The one that plays, or else the last that was told something, or the first there is;
  // nullptr without any.
  const Player *current() const;

  // To the current one. Before it is known which that is, it waits.
  void tell(const std::string &method);  // PlayPause, Stop, Next, Previous
  void seek(std::chrono::microseconds to);
  void raise();  // its window, if it can do that

 private:
  bool handle(DBusMessage *message);
  void look();                           // for all of them
  void load(const std::string &bus);     // one
  void take(Player &player, DBusMessage *answer);
  void named(const std::string &bus, DBusMessage *answer);
  void loaded();
  Player *find(const std::string &bus);

  std::function<void()> changed_;
  std::unique_ptr<DBus> bus_;
  std::vector<Player> all_;
  std::string last_;  // who was told something: it goes on, not another that is paused too
  std::string waiting_;  // what is to be told
  bool looked_ = false;
};

// "3:07", "1:02:45"
std::string play_time(std::chrono::microseconds time);

}  // namespace nde
