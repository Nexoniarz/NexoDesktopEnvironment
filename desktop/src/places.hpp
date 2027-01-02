// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where on the desktop the user has put the files: desktop.conf in the "nexo"
// folder of the user's configuration.
#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nde {

struct Slot {
  int column = 0, row = 0;
  auto operator<=>(const Slot &) const = default;
};

class Places {
 public:
  explicit Places(std::filesystem::path file) : file_(std::move(file)) {}

  void load();
  // A slot for each name: its own, or else the first free one from the top
  // left, column by column. Nothing when the screen is full.
  std::vector<std::optional<Slot>> arrange(const std::vector<std::string> &names, int columns,
                                           int rows) const;
  // Remembers all of them, so that the others stay when one is moved. A disk
  // that isn't there now keeps its slot, unless another one got it.
  bool keep(const std::vector<std::string> &names, const std::vector<std::optional<Slot>> &slots);
  bool rename(const std::string &from, const std::string &to);  // it stays where it is
  bool forget();  // all in order again
  bool empty() const { return slots_.empty(); }

 private:
  bool save() const;

  std::filesystem::path file_;
  std::map<std::string, Slot> slots_;
};

// Moves the chosen ones together, so that the one at `held` gets to `to`, or as near as all of
// them stay on the screen. What is there goes to the slots that they leave.
void move_slots(std::vector<std::optional<Slot>> &slots, const std::vector<bool> &chosen, std::size_t held, Slot to, int columns,
                int rows);

}  // namespace nde
