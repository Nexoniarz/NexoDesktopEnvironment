// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Files that are dragged, from any program, onto one of several places inside
// of a widget: a line of a list, a tab, a folder of the path.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

class N_Widget;

namespace nde {

class DropPlaces {
 public:
  struct Host {
    std::function<bool(int place)> takes;
    std::function<void(int place, const std::vector<std::filesystem::path> &files)> drop;
  };
  void host(Host host) { host_ = std::move(host); }

  // What the widget returns for this event; nothing if it isn't about a drag.
  // `place` is the one under the pointer, -1 for none.
  std::optional<int> handle(int event, int place, N_Widget &widget);
  int over() const { return over_; }  // the place to mark, -1 for none

 private:
  void mark(int place, N_Widget &widget);

  Host host_;
  int over_ = -1;
};

}  // namespace nde
