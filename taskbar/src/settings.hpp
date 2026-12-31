// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What the user has set up by using it: taskbar.conf and start.conf in the
// "nexo" folder of the user's configuration, with lines "name=value".
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "colours.hpp"

namespace nde {

class TaskbarSettings {
 public:
  explicit TaskbarSettings(std::filesystem::path file) : file_(std::move(file)) {}

  // False if there is no file yet, so the caller can choose the first pins.
  bool load();
  bool save() const;
  bool contains(const std::string &id) const;
  void toggle(const std::string &id);
  void move(const std::string &id, std::size_t to);

  std::vector<std::string> pinned;  // IDs, from left to right

 private:
  std::filesystem::path file_;
};

enum class TileSize { Small, Medium, Wide, Large };

struct Tile {
  std::string id;
  TileSize size = TileSize::Medium;
  std::optional<Hue> hue{};  // none chosen: one that goes with its icon
  bool operator==(const Tile &) const = default;
};

class StartSettings {
 public:
  explicit StartSettings(std::filesystem::path file) : file_(std::move(file)) {}

  bool load();
  bool save() const;
  bool contains(const std::string &id) const;
  void toggle(const std::string &id);
  void move(const std::string &id, const std::string &to);  // to the place of that one; if empty, to the end
  Tile *find(const std::string &id);  // nullptr if there is none

  // Not a program: it goes back to the desktop. Written like the others.
  static constexpr const char *kDesktop = "nexo:show.desktop";
  bool offer_desktop();  // puts it first, once; true if that has changed something

  std::vector<Tile> tiles;
  Pattern pattern = Pattern::Ribbons;
  Hue background = Hue::Violet;

 private:
  bool desktop_offered_ = false;  // whoever has removed it doesn't get it again
  std::filesystem::path file_;
};

// Where a tile goes, in units of a small one.
struct Place {
  int column = 0, row = 0, width = 0, height = 0;
};
// Tiles fill groups four units wide from top to bottom, then the next group.
// Each takes the first room that is large enough.
constexpr int kGroupColumns = 4;
std::vector<Place> place_tiles(const std::vector<Tile> &tiles, int rows);

}  // namespace nde
