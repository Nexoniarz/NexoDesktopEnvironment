// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What has been done with files, to undo it and do it again.
#pragma once

#include <deque>
#include <utility>
#include <vector>

#include "work.hpp"

namespace nexo {

class History {
 public:
  using Step = std::vector<Change>;

  void add(Step step) {
    if (step.empty()) return;
    redo_.clear();
    keep(undo_, std::move(step));
  }
  // What an undo has taken back, and what doing it again has done.
  void undone(Step step) { keep(redo_, std::move(step)); }
  void redone(Step step) { keep(undo_, std::move(step)); }

  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }
  Step take_undo() { return take(undo_); }
  Step take_redo() { return take(redo_); }

 private:
  static void keep(std::deque<Step> &steps, Step step) {
    constexpr std::size_t kMost = 100;
    if (step.empty()) return;
    steps.push_back(std::move(step));
    if (steps.size() > kMost) steps.pop_front();
  }
  static Step take(std::deque<Step> &steps) {
    if (steps.empty()) return {};
    Step out = std::move(steps.back());
    steps.pop_back();
    return out;
  }

  std::deque<Step> undo_, redo_;
};

}  // namespace nexo
