// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "places.hpp"

#include <algorithm>
#include <charconv>
#include <set>
#include <string_view>

#include "lines.hpp"

namespace nde {

namespace {

// "3 1"
std::optional<Slot> read_slot(std::string_view text) {
  Slot slot;
  const char *end = text.data() + text.size();
  const auto column = std::from_chars(text.data(), end, slot.column);
  if (column.ec != std::errc() || column.ptr == end || *column.ptr != ' ') return std::nullopt;
  const auto row = std::from_chars(column.ptr + 1, end, slot.row);
  if (row.ec != std::errc() || row.ptr != end || slot.column < 0 || slot.row < 0) return std::nullopt;
  return slot;
}

}  // namespace

void Places::load() {
  slots_.clear();
  read_lines(file_, [this](std::string_view place, const std::string &name) {
    if (const auto slot = read_slot(place); slot && !name.empty()) slots_.insert_or_assign(name, *slot);
  });
}

std::vector<std::optional<Slot>> Places::arrange(const std::vector<std::string> &names, int columns,
                                                 int rows) const {
  std::vector<std::optional<Slot>> out(names.size());
  std::set<Slot> taken;
  for (std::size_t i = 0; i < names.size(); ++i) {
    const auto it = slots_.find(names[i]);
    if (it == slots_.end() || it->second.column >= columns || it->second.row >= rows) continue;
    if (taken.insert(it->second).second) out[i] = it->second;
  }
  Slot next;
  for (auto &slot : out) {
    if (slot) continue;
    while (next.column < columns && taken.contains(next))
      next = next.row + 1 < rows ? Slot{next.column, next.row + 1} : Slot{next.column + 1, 0};
    if (next.column >= columns) break;
    taken.insert(next);
    slot = next;
  }
  return out;
}

bool Places::keep(const std::vector<std::string> &names,
                  const std::vector<std::optional<Slot>> &slots) {
  std::erase_if(slots_, [&](const auto &known) {
    const bool is_file = known.first.find('/') == std::string::npos;
    return is_file || std::ranges::find(names, known.first) != names.end() ||
           std::ranges::find(slots, std::optional(known.second)) != slots.end();
  });
  for (std::size_t i = 0; i < names.size() && i < slots.size(); ++i)
    // A name with a line break can't be in the file, and gets a free slot each time.
    if (slots[i] && names[i].find('\n') == std::string::npos) slots_.emplace(names[i], *slots[i]);
  return save();
}

bool Places::rename(const std::string &from, const std::string &to) {
  auto slot = slots_.extract(from);
  if (slot.empty()) return true;
  slots_.insert_or_assign(to, slot.mapped());
  return save();
}

bool Places::forget() {
  slots_.clear();
  return save();
}

bool Places::save() const {
  std::string text = "# Column and row of the files on the desktop, written by nexo-desktop.\n";
  for (const auto &[name, slot] : slots_)
    text += std::to_string(slot.column) + " " + std::to_string(slot.row) + "=" + name + "\n";
  return write_file(file_, text);
}

void move_slots(std::vector<std::optional<Slot>> &slots, const std::vector<bool> &chosen, std::size_t held, Slot to, int columns,
                int rows) {
  if (held >= slots.size() || chosen.size() != slots.size() || !chosen[held] || !slots[held]) return;
  int right = to.column - slots[held]->column, down = to.row - slots[held]->row;
  std::set<Slot> left;  // free once they are gone
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (!chosen[i] || !slots[i]) continue;
    left.insert(*slots[i]);
    right = std::clamp(right, -slots[i]->column, columns - 1 - slots[i]->column);
    down = std::clamp(down, -slots[i]->row, rows - 1 - slots[i]->row);
  }
  std::set<Slot> taken;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (!chosen[i] || !slots[i]) continue;
    slots[i] = Slot{slots[i]->column + right, slots[i]->row + down};
    taken.insert(*slots[i]);
    left.erase(*slots[i]);
  }
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (chosen[i] || !slots[i] || !taken.contains(*slots[i])) continue;
    slots[i] = *left.begin();  // as many were left as were taken
    left.erase(left.begin());
  }
}

}  // namespace nde
