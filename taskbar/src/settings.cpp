// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "settings.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <utility>
#include <string_view>

#include "lines.hpp"

namespace nde {

namespace {

constexpr std::string_view kStill = "still";
constexpr std::size_t kMaxEntries = 200, kMaxGroups = 50;
constexpr std::string_view kIdEnd = ".desktop ";  // IDs themselves may have spaces
constexpr std::array<std::pair<std::string_view, TileSize>, 4> kSizes{
    {{"small", TileSize::Small}, {"medium", TileSize::Medium}, {"wide", TileSize::Wide},
     {"large", TileSize::Large}}};

}  // namespace

bool TaskbarSettings::load() {
  pinned.clear();
  return read_lines(file_, [this](std::string_view name, const std::string &value) {
    if (name == "pinned" && !value.empty() && !contains(value) && pinned.size() < kMaxEntries)
      pinned.push_back(value);
  });
}

bool TaskbarSettings::save() const {
  std::string text = "# The programs that are kept on the taskbar, from its start on.\n";
  for (const std::string &id : pinned) text += "pinned=" + id + "\n";
  return write_file(file_, text);
}

bool TaskbarSettings::contains(const std::string &id) const {
  return std::ranges::find(pinned, id) != pinned.end();
}

void TaskbarSettings::toggle(const std::string &id) {
  if (std::erase(pinned, id) == 0) pinned.push_back(id);
}

void TaskbarSettings::move(const std::string &id, std::size_t to) {
  if (std::erase(pinned, id) == 0) return;
  pinned.insert(pinned.begin() + static_cast<std::ptrdiff_t>(std::min(to, pinned.size())), id);
}

bool StartSettings::load() {
  tiles.clear();
  groups = {""};
  const bool there = read_lines(file_, [this](std::string_view name, const std::string &value) {
    if (name == "pattern") {
      pattern = pattern_by_name(value).value_or(pattern);
    }
    if (name == "desktop-offered") desktop_offered_ = value == "yes";
    if (name == "background") background = hue_by_name(value).value_or(background);
    if (name == "group" && groups.size() < kMaxGroups) {
      if (tiles.empty() && groups.size() == 1 && groups[0].empty()) groups[0] = value;  // the first one
      else groups.push_back(value);
    }
    if (name != "tile" || tiles.size() >= kMaxEntries) return;
    const auto end = value.find(kIdEnd);
    Tile tile{.id = end == std::string::npos ? value : value.substr(0, end + kIdEnd.size() - 1)};
    std::istringstream words(value.substr(tile.id.size()));
    for (std::string word; words >> word;) {
      for (const auto &[size_name, size] : kSizes)
        if (word == size_name) tile.size = size;
      if (const auto hue = hue_by_name(word)) tile.hue = hue;
      if (word == kStill) tile.still = true;
    }
    tile.group = groups.size() - 1;
    if (!tile.id.empty() && !contains(tile.id)) tiles.push_back(std::move(tile));
  });
  tidy();
  return there;
}

bool StartSettings::save() const {
  std::string text =
      "# The start screen: its pattern and colour, and its tiles. A tile is a program, its size\n"
      "# (small, medium, wide or large) and, unless it goes with its icon, a colour; \"still\" if it\n"
      "# never shows what is new. A group has the tiles that follow.\n";
  for (const auto &[value, name] : kPatterns)
    if (value == pattern) text.append("pattern=").append(name).append("\n");
  text.append("background=").append(info(background).name).append("\n");
  if (desktop_offered_) text += "desktop-offered=yes\n";
  std::size_t group = 0;
  if (!groups[0].empty()) text += "group=" + groups[0] + "\n";
  for (const Tile &tile : tiles) {
    for (; group < tile.group && group + 1 < groups.size(); ++group) text += "group=" + groups[group + 1] + "\n";
    text += "tile=" + tile.id;
    for (const auto &[word, size] : kSizes)
      if (size == tile.size) text.append(" ").append(word);
    if (tile.hue) text.append(" ").append(info(*tile.hue).name);
    if (tile.still) text.append(" ").append(kStill);
    text += "\n";
  }
  return write_file(file_, text);
}

bool StartSettings::offer_desktop() {
  if (std::exchange(desktop_offered_, true)) return false;
  if (!contains(kDesktop)) tiles.insert(tiles.begin(), {.id = kDesktop, .size = TileSize::Wide});
  return true;
}

bool StartSettings::contains(const std::string &id) const {
  return std::ranges::find(tiles, id, &Tile::id) != tiles.end();
}

void StartSettings::toggle(const std::string &id) {
  if (std::erase_if(tiles, [&](const Tile &t) { return t.id == id; }) == 0) tiles.push_back({.id = id, .group = groups.size() - 1});
  tidy();
}

void StartSettings::put_into(const std::string &id, std::size_t group) {
  Tile *tile = find(id);
  if (!tile || group > groups.size() || group >= kMaxGroups) return;
  if (group == groups.size()) groups.emplace_back();
  tile->group = group;
  // Behind those that are there.
  const auto at = tiles.begin() + (tile - tiles.data());
  std::rotate(at, at + 1, tiles.end());
  tidy();
}

void StartSettings::tidy() {
  for (Tile &tile : tiles) tile.group = std::min(tile.group, groups.size() - 1);
  std::ranges::stable_sort(tiles, {}, &Tile::group);
  std::vector<std::string> used;
  std::size_t last = groups.size();  // none yet
  for (Tile &tile : tiles) {
    if (tile.group != last) {
      last = tile.group;
      used.push_back(groups[last]);
    }
    tile.group = used.size() - 1;
  }
  if (used.empty()) used.emplace_back();
  groups = std::move(used);
}

void StartSettings::move(const std::string &id, const std::string &to) {
  const auto from = std::ranges::find(tiles, id, &Tile::id);
  if (from == tiles.end()) return;
  const auto goal = to.empty() ? tiles.end() - 1 : std::ranges::find(tiles, to, &Tile::id);
  if (goal == tiles.end()) return;
  from->group = goal->group;
  if (from < goal) std::rotate(from, from + 1, goal + 1);
  else std::rotate(goal, from, from + 1);
}

Tile *StartSettings::find(const std::string &id) {
  const auto it = std::ranges::find(tiles, id, &Tile::id);
  return it == tiles.end() ? nullptr : &*it;
}

std::vector<Place> place_tiles(const std::vector<Tile> &tiles, int rows) {
  constexpr int kLargest = 4, kBlock = 2;  // the side of a large and of a medium one
  rows = std::max(rows, kLargest);
  std::vector<bool> taken;  // page by page, row by row
  const auto cell = [&](int page, int row, int column) {
    const auto index = static_cast<std::size_t>((page * rows + row) * kGroupColumns + column);
    if (index >= taken.size()) taken.resize(index + 1);
    return taken[index];  // a reference into the vector<bool>
  };
  std::vector<Place> out;
  int first = 0, last = -1;  // pages: where the group begins, and the last one with tiles
  std::size_t group = tiles.empty() ? 0 : tiles[0].group;
  for (const Tile &tile : tiles) {
    Place p;
    p.width = tile.size == TileSize::Small ? 1 : tile.size == TileSize::Medium ? 2 : 4;
    p.height = tile.size == TileSize::Small ? 1 : tile.size == TileSize::Large ? 4 : 2;
    const bool small = tile.size == TileSize::Small;
    const auto fits = [&](int page, int row, int column) {
      if (row + p.height > rows) return false;
      for (int r = row; r < row + p.height; ++r)
        for (int c = column; c < column + p.width; ++c)
          if (cell(page, r, c)) return false;
      return true;
    };
    if (tile.group != group) {
      group = tile.group;
      first = last + 1;
    }
    // All keep to the grid of medium ones. Small ones fill the place of one, four together, before
    // they begin another.
    const int inside = small ? kBlock * kBlock : 1;
    bool placed = false;
    for (int page = first; !placed; ++page)
      for (int row = 0; !placed && row < rows; row += kBlock)
        for (int column = 0; !placed && column + p.width <= kGroupColumns; column += kBlock)
          for (int part = 0; !placed && part < inside; ++part) {
            const int r = row + part / kBlock, c = column + part % kBlock;
            if (!fits(page, r, c)) continue;
            for (int y = r; y < r + p.height; ++y)
              for (int x = c; x < c + p.width; ++x) taken[static_cast<std::size_t>((page * rows + y) * kGroupColumns + x)] = true;
            p.column = page * kGroupColumns + c;
            p.row = r;
            placed = true;
            last = std::max(last, page);
          }
    out.push_back(p);
  }
  return out;
}

}  // namespace nde
