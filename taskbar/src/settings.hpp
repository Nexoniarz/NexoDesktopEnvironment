// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the user has set up by using it: taskbar.conf and start.conf in the
// "nexo" folder of the user's configuration, with lines "name=value".
#pragma once

#include <filesystem>
#include <optional>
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

// Where the user has put a tile inside its group, in units of a small one.
struct Spot {
  int column = 0, row = 0;
  bool operator==(const Spot &) const = default;
};

struct Tile {
  std::string id;
  TileSize size = TileSize::Medium;
  std::optional<Hue> hue{};  // none chosen: one that goes with its icon
  std::size_t group = 0;     // its number among the groups
  bool still = false;        // it only shows its icon
  std::optional<Spot> spot{};  // none yet: behind the others
  bool operator==(const Tile &) const = default;
};

class StartSettings {
 public:
  explicit StartSettings(std::filesystem::path file) : file_(std::move(file)) {}

  bool load();
  bool save() const;
  bool contains(const std::string &id) const;
  void toggle(const std::string &id);
  // There it stays, with `rows` on the screen. Only those that are in the way go: to where it came from, or
  // to the nearest free place.
  void put(const std::string &id, std::size_t group, Spot spot, int rows);
  // Groups of tiles with names. The first one has none unless the user gives it one, and is for
  // all that wasn't put into another. One without tiles goes.
  void put_into(const std::string &id, std::size_t group);  // one more than there are: a new one
  void join(std::size_t group);  // with the one before, and its tiles stay beside those
  void tidy();  // tiles in the order of their groups, and no group without any
  Tile *find(const std::string &id);  // nullptr if there is none

  // Not a program: it goes back to the desktop. Written like the others.
  static constexpr const char *kDesktop = "nexo:show.desktop";
  static constexpr const char *kWeather = "nexo:weather.desktop";  // the forecast
  bool offer_desktop();  // puts it first, once; true if that has changed something

  std::vector<Tile> tiles;  // those of a group stand together
  std::vector<std::string> groups{""};
  Pattern pattern = Pattern::Ribbons;
  Hue background = Hue::Violet;

 private:
  bool desktop_offered_ = false;  // whoever has removed it doesn't get it again
  std::filesystem::path file_;
};

// Where a tile goes, in units of a small one.
struct Place {
  int column = 0, row = 0, width = 0, height = 0;
  int first = 0;  // the column where its group begins
  Spot spot() const { return {column - first, row}; }
};
// Tiles stand in columns four units wide; each group begins a new one. Those with a spot are there, and what
// is free beside them stays free. The others come behind them, from top to bottom; so does one whose spot
// isn't on this screen. All but small ones keep to the grid of medium ones, and small ones that
// have no spot stand by four in the room of a medium one.
constexpr int kGroupColumns = 4;
std::vector<Place> place_tiles(const std::vector<Tile> &tiles, int rows);

// What is at a page (a column four units wide): a group, and how many of its pages are before. Behind a group,
// and behind all, it is a new page of that group.
struct Page {
  std::size_t group = 0;
  int number = 0;
  bool operator==(const Page &) const = default;
};
Page page_at(const std::vector<Tile> &tiles, const std::vector<Place> &places, int page, bool behind);

}  // namespace nde
