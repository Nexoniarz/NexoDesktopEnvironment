// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "settings.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <sstream>
#include <utility>
#include <string_view>
#include <tuple>

#include "lines.hpp"

namespace nde {

namespace {

constexpr std::string_view kStill = "still";
constexpr std::size_t kMaxEntries = 200, kMaxGroups = 50;
constexpr std::string_view kIdEnd = ".desktop ";  // IDs themselves may have spaces
constexpr std::array<std::pair<std::string_view, TileSize>, 4> kSizes{
    {{"small", TileSize::Small}, {"medium", TileSize::Medium}, {"wide", TileSize::Wide},
     {"large", TileSize::Large}}};
constexpr std::string_view kAt = "at:";  // and the column, a comma, the row
constexpr int kLargest = 4, kBlock = 2;  // the side of a large and of a medium one
constexpr int kMostColumns = kGroupColumns * static_cast<int>(kMaxEntries), kMostRows = 1000;  // no larger spots are read

// Its room there; within the grid if it isn't.
Place room(TileSize size, Spot spot) {
  Place p;
  p.width = size == TileSize::Small ? 1 : size == TileSize::Medium ? kBlock : kLargest;
  p.height = size == TileSize::Small ? 1 : size == TileSize::Large ? kLargest : kBlock;
  const int step = std::min(p.width, kBlock), page = spot.column / kGroupColumns;
  p.column = page * kGroupColumns + std::min(spot.column % kGroupColumns / step * step, kGroupColumns - p.width);
  p.row = spot.row / step * step;
  return p;
}

bool overlap(const Place &a, const Place &b) {
  return a.column < b.column + b.width && b.column < a.column + a.width && a.row < b.row + b.height && b.row < a.row + a.height;
}

std::optional<Spot> read_spot(std::string_view word) {
  Spot spot;
  if (!word.starts_with(kAt)) return std::nullopt;
  const char *const end = word.data() + word.size();
  const auto column = std::from_chars(word.data() + kAt.size(), end, spot.column);
  if (column.ec != std::errc() || column.ptr == end || *column.ptr != ',') return std::nullopt;
  const auto row = std::from_chars(column.ptr + 1, end, spot.row);
  const bool good = row.ec == std::errc() && row.ptr == end && spot.column >= 0 && spot.column < kMostColumns && spot.row >= 0 && spot.row < kMostRows;
  return good ? std::optional(spot) : std::nullopt;
}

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
      if (const auto spot = read_spot(word)) tile.spot = spot;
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
      "# never shows what is new. \"at:\" is its column and row in the group, in units of a small one.\n"
      "# A group has the tiles that follow.\n";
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
    if (tile.spot) text.append(" ").append(kAt).append(std::to_string(tile.spot->column)).append(",").append(std::to_string(tile.spot->row));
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
  if (tile->group != group) tile->spot.reset();
  tile->group = group;
  // Behind those that are there.
  const auto at = tiles.begin() + (tile - tiles.data());
  std::rotate(at, at + 1, tiles.end());
  tidy();
}

void StartSettings::tidy() {
  for (Tile &tile : tiles) tile.group = std::min(tile.group, groups.size() - 1);
  // As they are read: page by page, and there row by row. Those without a spot are behind.
  std::ranges::stable_sort(tiles, {}, [](const Tile &t) {
    return t.spot ? std::tuple(t.group, t.spot->column / kGroupColumns, t.spot->row, t.spot->column)
                  : std::tuple(t.group, std::numeric_limits<int>::max(), 0, 0);
  });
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
  // No empty page before the first tile.
  for (std::size_t i = 0; i < tiles.size();) {
    const std::size_t group = tiles[i].group;
    const int before = tiles[i].spot ? tiles[i].spot->column / kGroupColumns * kGroupColumns : 0;
    for (; i < tiles.size() && tiles[i].group == group; ++i)
      if (tiles[i].spot) tiles[i].spot->column -= before;
  }
}

void StartSettings::join(std::size_t group) {
  if (group == 0 || group >= groups.size()) return;
  int pages = 0;
  for (const Tile &tile : tiles)
    if (tile.group == group - 1 && tile.spot) pages = std::max(pages, tile.spot->column / kGroupColumns + 1);
  for (Tile &tile : tiles) {
    if (tile.group != group) continue;
    tile.group = group - 1;
    if (tile.spot) tile.spot->column += pages * kGroupColumns;
  }
  tidy();
}

void StartSettings::put(const std::string &id, std::size_t group, Spot spot, int rows) {
  Tile *const tile = find(id);
  if (!tile || group >= groups.size()) return;
  rows = std::max(rows, kLargest);
  const std::optional<Spot> before = tile->group == group ? tile->spot : std::nullopt;
  Place goal = room(tile->size, spot);
  if (goal.row + goal.height > rows) goal = room(tile->size, {spot.column, rows - goal.height});
  tile->group = group;
  tile->spot = Spot{goal.column, goal.row};

  std::vector<Tile *> in_the_way;
  for (Tile &other : tiles)
    if (&other != tile && other.group == group && other.spot && overlap(room(other.size, *other.spot), goal)) in_the_way.push_back(&other);
  std::vector<Spot> left;
  for (Tile *other : in_the_way) left.push_back(*std::exchange(other->spot, std::nullopt));

  const auto free = [&](const Place &p) {
    return p.row + p.height <= rows && std::ranges::none_of(tiles, [&](const Tile &t) {
      return t.group == group && t.spot && overlap(room(t.size, *t.spot), p);
    });
  };
  for (std::size_t i = 0; i < in_the_way.size(); ++i) {
    Tile &other = *in_the_way[i];
    if (before) {  // they change places, if it has the room
      const Spot there{before->column + left[i].column - goal.column, before->row + left[i].row - goal.row};
      if (there.column >= 0 && there.row >= 0) {
        const Place p = room(other.size, there);
        if (Spot{p.column, p.row} == there && free(p)) {
          other.spot = there;
          continue;
        }
      }
    }
    int pages = 1;
    for (const Tile &t : tiles)
      if (t.group == group && t.spot) pages = std::max(pages, t.spot->column / kGroupColumns + 1);
    const Place old = room(other.size, left[i]);
    const int step = std::min(old.width, kBlock);
    int nearest = std::numeric_limits<int>::max();
    // A page more only when there is no room on those that there are; a page has room for each of them.
    for (int page = 0; page <= pages && (page < pages || !other.spot); ++page)
      for (int row = 0; row + old.height <= rows; row += step)
        for (int column = 0; column + old.width <= kGroupColumns; column += step) {
          const Place p = room(other.size, {page * kGroupColumns + column, row});
          const int dx = p.column - old.column, dy = p.row - old.row, far = dx * dx + dy * dy;
          if (far >= nearest) continue;
          // Its own spot is none while this looks.
          const auto kept = std::exchange(other.spot, std::nullopt);
          const bool good = free(p);
          other.spot = good ? std::optional(Spot{p.column, p.row}) : kept;
          if (good) nearest = far;
        }
  }
}

Tile *StartSettings::find(const std::string &id) {
  const auto it = std::ranges::find(tiles, id, &Tile::id);
  return it == tiles.end() ? nullptr : &*it;
}

std::vector<Place> place_tiles(const std::vector<Tile> &tiles, int rows) {
  rows = std::max(rows, kLargest);
  std::vector<bool> taken;  // page by page, row by row
  const auto cell = [&](int row, int column) {  // which one it is there
    const auto index = static_cast<std::size_t>((column / kGroupColumns * rows + row) * kGroupColumns + column % kGroupColumns);
    if (index >= taken.size()) taken.resize(index + 1);
    return index;
  };
  const auto take = [&](const Place &p) {  // false if there is no room
    if (p.row + p.height > rows) return false;
    for (int r = p.row; r < p.row + p.height; ++r)
      for (int c = p.column; c < p.column + p.width; ++c)
        if (taken[cell(r, c)]) return false;
    for (int r = p.row; r < p.row + p.height; ++r)
      for (int c = p.column; c < p.column + p.width; ++c) taken[cell(r, c)] = true;
    return true;
  };
  std::vector<Place> out(tiles.size());
  int first = 0;  // the page where the group begins
  for (std::size_t begin = 0, end = 0; begin < tiles.size(); begin = end) {
    while (end < tiles.size() && tiles[end].group == tiles[begin].group) ++end;
    int last = first, bottom = 0;  // the last page with a tile, and how far down they go there
    const auto keep = [&](std::size_t i, Place p) {
      p.first = first * kGroupColumns;
      out[i] = p;
      const int page = p.column / kGroupColumns;
      bottom = page > last ? p.row + p.height : page == last ? std::max(bottom, p.row + p.height) : bottom;
      last = std::max(last, page);
    };
    std::vector<std::size_t> rest;
    for (std::size_t i = begin; i < end; ++i) {
      if (const auto &spot = tiles[i].spot) {
        Place p = room(tiles[i].size, *spot);
        p.column += first * kGroupColumns;
        if (take(p)) {
          keep(i, p);
          continue;
        }
      }
      rest.push_back(i);
    }
    const int from_page = last, from_row = bottom > 0 ? (bottom - 1) / kBlock * kBlock : 0;
    for (const std::size_t i : rest) {
      // Small ones fill the place of a medium one, four together, before they begin another.
      const int inside = tiles[i].size == TileSize::Small ? kBlock * kBlock : 1;
      bool placed = false;
      for (int page = from_page; !placed; ++page)
        for (int row = page == from_page ? from_row : 0; !placed && row < rows; row += kBlock)
          for (int column = 0; !placed && column < kGroupColumns; column += kBlock)
            for (int part = 0; !placed && part < inside; ++part) {
              const Spot spot{page * kGroupColumns + column + part % kBlock, row + part / kBlock};
              const Place p = room(tiles[i].size, spot);
              if (Spot{p.column, p.row} != spot || !take(p)) continue;
              keep(i, p);
              placed = true;
            }
    }
    first = last + 1;
  }
  return out;
}

Page page_at(const std::vector<Tile> &tiles, const std::vector<Place> &places, int page, bool behind) {
  Page out;
  for (std::size_t begin = 0, end = 0; begin < tiles.size(); begin = end) {
    int last = 0;
    for (; end < tiles.size() && tiles[end].group == tiles[begin].group; ++end) last = std::max(last, places[end].column / kGroupColumns);
    const int first = places[begin].first / kGroupColumns;
    out = {tiles[begin].group, std::clamp(page - first, 0, last - first + 1)};
    if (page < last || (page == last && !behind)) return out;
    if (page == last) return {out.group, last - first + 1};
  }
  return out;
}

}  // namespace nde
