// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What was copied before, if the user wants that. Only in memory; it forgets by
// itself. Without the toolkit and the bus.
#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

#include "item.hpp"

namespace nde {

enum class CopyKind { Text, Files, Picture };

// The targets that say what it is.
struct Targets {
  std::vector<xcb_atom_t> texts;  // in UTF-8, the best first
  xcb_atom_t files = XCB_ATOM_NONE, picture = XCB_ATOM_NONE;
};

struct Copy {
  std::uint32_t id = 0;
  CopyKind kind = CopyKind::Text;
  std::string text;  // the start of it; may have any bytes but NUL. Of files, their addresses
  Items items;
  std::chrono::steady_clock::time_point when;

  const Item *item(xcb_atom_t target) const;
  std::size_t size() const;
};

class History {
 public:
  using Clock = std::chrono::steady_clock;
  static constexpr std::size_t kMost = 40;                       // things
  static constexpr std::size_t kMostBytes = 32U * 1024 * 1024;   // all together
  static constexpr std::size_t kLargest = 8U * 1024 * 1024;      // of one; larger ones aren't kept

  explicit History(Targets targets) : targets_(std::move(targets)) {}

  // Off, it forgets all at once. `keep` is how long one stays; zero: until the end.
  void set(bool on, std::chrono::minutes keep);
  bool on() const { return on_; }

  // Each returns whether something has changed.
  bool add(const Items &items, Clock::time_point now);  // again: it is the newest then
  bool take_back(const Items &items);                   // it was removed from the clipboard on purpose
  bool forget(std::uint32_t id);
  bool clear();
  bool expire(Clock::time_point now);

  std::optional<Clock::time_point> next_end() const;
  const Copy *find(std::uint32_t id) const;
  const std::deque<Copy> &all() const { return all_; }  // the newest first
  const Targets &targets() const { return targets_; }

 private:
  Targets targets_;
  bool on_ = false;
  std::chrono::minutes keep_{0};
  std::uint32_t last_ = 0;
  std::deque<Copy> all_;
};

}  // namespace nde
