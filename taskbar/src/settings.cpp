// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "settings.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <sstream>
#include <string_view>
#include <system_error>

namespace nde {

namespace {

constexpr std::size_t kMaxEntries = 200;
constexpr std::string_view kIdEnd = ".desktop ";  // IDs themselves may have spaces
constexpr std::array<std::pair<std::string_view, TileSize>, 4> kSizes{
    {{"small", TileSize::Small}, {"medium", TileSize::Medium}, {"wide", TileSize::Wide},
     {"large", TileSize::Large}}};

using Setting = std::function<void(std::string_view name, const std::string &value)>;

bool read_lines(const std::filesystem::path &file, const Setting &set) {
  std::ifstream in(file);
  if (!in) return false;
  for (std::string line; std::getline(in, line);) {
    const auto equals = line.find('=');
    if (line.starts_with('#') || equals == std::string::npos) continue;
    set(std::string_view(line).substr(0, equals), line.substr(equals + 1));
  }
  return true;
}

// First beside it, then in its place: never half a file.
bool write_file(const std::filesystem::path &file, const std::string &text) {
  std::error_code error;
  std::filesystem::create_directories(file.parent_path(), error);
  std::filesystem::path part = file;
  part += ".part";
  std::ofstream out(part, std::ios::trunc);
  out << text;
  out.close();
  if (!out) return false;
  std::filesystem::rename(part, file, error);
  return !error;
}

}  // namespace

bool TaskbarSettings::load() {
  pinned.clear();
  return read_lines(file_, [this](std::string_view name, const std::string &value) {
    if (name == "small") small = value == "yes";
    if (name == "pinned" && !value.empty() && !contains(value) && pinned.size() < kMaxEntries)
      pinned.push_back(value);
  });
}

bool TaskbarSettings::save() const {
  std::string text = "# The taskbar: small buttons, and the programs kept on it from left to right.\n";
  text += small ? "small=yes\n" : "small=no\n";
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
  return read_lines(file_, [this](std::string_view name, const std::string &value) {
    if (name == "pattern") {
      const auto it = std::ranges::find(kPatterns, value, [](const auto &p) { return p.second; });
      if (it != kPatterns.end()) pattern = it->first;
    }
    if (name == "background") background = hue_by_name(value).value_or(background);
    if (name != "tile" || tiles.size() >= kMaxEntries) return;
    const auto end = value.find(kIdEnd);
    Tile tile{.id = end == std::string::npos ? value : value.substr(0, end + kIdEnd.size() - 1)};
    std::istringstream words(value.substr(tile.id.size()));
    for (std::string word; words >> word;) {
      for (const auto &[size_name, size] : kSizes)
        if (word == size_name) tile.size = size;
      if (const auto hue = hue_by_name(word)) tile.hue = hue;
    }
    if (!tile.id.empty() && !contains(tile.id)) tiles.push_back(std::move(tile));
  });
}

bool StartSettings::save() const {
  std::string text =
      "# The start screen: its pattern and colour, and its tiles. A tile is a program, its size\n"
      "# (small, medium, wide or large) and, unless it goes with its icon, a colour.\n";
  for (const auto &[value, name] : kPatterns)
    if (value == pattern) text.append("pattern=").append(name).append("\n");
  text.append("background=").append(info(background).name).append("\n");
  for (const Tile &tile : tiles) {
    text += "tile=" + tile.id;
    for (const auto &[word, size] : kSizes)
      if (size == tile.size) text.append(" ").append(word);
    if (tile.hue) text.append(" ").append(info(*tile.hue).name);
    text += "\n";
  }
  return write_file(file_, text);
}

bool StartSettings::contains(const std::string &id) const {
  return std::ranges::find(tiles, id, &Tile::id) != tiles.end();
}

void StartSettings::toggle(const std::string &id) {
  if (std::erase_if(tiles, [&](const Tile &t) { return t.id == id; }) == 0) tiles.push_back({.id = id});
}

Tile *StartSettings::find(const std::string &id) {
  const auto it = std::ranges::find(tiles, id, &Tile::id);
  return it == tiles.end() ? nullptr : &*it;
}

std::vector<Place> place_tiles(const std::vector<Tile> &tiles, int rows) {
  constexpr int kLargest = 4;
  rows = std::max(rows, kLargest);
  std::vector<bool> taken;  // group by group, row by row
  const auto cell = [&](int group, int row, int column) {
    const auto index = static_cast<std::size_t>((group * rows + row) * kGroupColumns + column);
    if (index >= taken.size()) taken.resize(index + 1);
    return taken[index];  // a reference into the vector<bool>
  };
  std::vector<Place> out;
  for (const Tile &tile : tiles) {
    Place p;
    p.width = tile.size == TileSize::Small ? 1 : tile.size == TileSize::Medium ? 2 : 4;
    p.height = tile.size == TileSize::Small ? 1 : tile.size == TileSize::Large ? 4 : 2;
    // Only small ones fill single cells; others keep to the grid of medium ones.
    const int step = std::min(p.width, 2);
    const auto fits = [&](int group, int row, int column) {
      for (int r = row; r < row + p.height; ++r)
        for (int c = column; c < column + p.width; ++c)
          if (cell(group, r, c)) return false;
      return true;
    };
    bool placed = false;
    for (int group = 0; !placed; ++group)
      for (int row = 0; !placed && row + p.height <= rows; row += step)
        for (int column = 0; !placed && column + p.width <= kGroupColumns; column += step) {
          if (!fits(group, row, column)) continue;
          for (int r = row; r < row + p.height; ++r)
            for (int c = column; c < column + p.width; ++c) {
              cell(group, r, c);
              taken[static_cast<std::size_t>((group * rows + r) * kGroupColumns + c)] = true;
            }
          p.column = group * kGroupColumns + column;
          p.row = row;
          placed = true;
        }
    out.push_back(p);
  }
  return out;
}

}  // namespace nde
