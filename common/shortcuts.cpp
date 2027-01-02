// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "shortcuts.hpp"

#include <algorithm>
#include <charconv>

namespace nde {

namespace {

struct KeyName {
  int key;
  const char *name;
};

// Keysyms, from X11/keysymdef.h. Letters and digits are their own names.
constexpr KeyName kNames[] = {
    {0xff09, "Tab"},       {0xff0d, "Return"}, {0xff1b, "Escape"}, {0xff08, "BackSpace"}, {0xff63, "Insert"},
    {0xffff, "Delete"},    {0xff50, "Home"},   {0xff57, "End"},    {0xff55, "Page_Up"},   {0xff56, "Page_Down"},
    {0xff51, "Left"},      {0xff53, "Right"},  {0xff52, "Up"},     {0xff54, "Down"},      {' ', "Space"},
    {0xffab, "KP_Plus"},   {0xffad, "KP_Minus"}, {0xffb0, "KP_0"}, {0xff8d, "KP_Enter"},  {'+', "Plus"},
    {'-', "Minus"},        {'=', "Equal"},     {',', "Comma"},     {'.', "Period"}};
constexpr int kF1 = 0xffbe, kLastF = 24;

char small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, {}, small, small);
}

int key_of(std::string_view name) {
  for (const KeyName &known : kNames)
    if (same(name, known.name)) return known.key;
  if (name.size() == 1 && name[0] > ' ' && name[0] < 0x7f) return small(name[0]);
  int number = 0;
  const char *const end = name.data() + name.size();
  if (name.size() < 2 || small(name[0]) != 'f') return 0;
  const auto [at, error] = std::from_chars(name.data() + 1, end, number);
  return error == std::errc() && at == end && number >= 1 && number <= kLastF ? kF1 + number - 1 : 0;
}

}  // namespace

std::optional<Shortcut> parse_shortcut(std::string_view text) {
  Shortcut out;
  for (std::size_t plus = text.find('+'); plus != std::string_view::npos && plus > 0 && plus + 1 < text.size();
       plus = text.find('+')) {
    const std::string_view held = text.substr(0, plus);
    if (same(held, "Ctrl")) out.control = true;
    else if (same(held, "Shift")) out.shift = true;
    else if (same(held, "Alt")) out.alt = true;
    else return std::nullopt;
    text.remove_prefix(plus + 1);
  }
  out.key = key_of(text);
  if (out.key == 0) return std::nullopt;
  return out;
}

std::string text_of(const Shortcut &shortcut) {
  std::string out;
  if (shortcut.control) out += "Ctrl+";
  if (shortcut.shift) out += "Shift+";
  if (shortcut.alt) out += "Alt+";
  for (const KeyName &known : kNames)
    if (known.key == shortcut.key) return out + known.name;
  if (shortcut.key >= kF1 && shortcut.key < kF1 + kLastF) return out + "F" + std::to_string(shortcut.key - kF1 + 1);
  if (shortcut.key <= ' ' || shortcut.key >= 0x7f) return {};
  const char c = static_cast<char>(shortcut.key);
  return out + (c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
}

bool fits(const Shortcut &shortcut, bool alone) {
  if (text_of(shortcut).empty()) return false;
  if (shortcut.control || shortcut.alt) return true;
  if (shortcut.key >= kF1 && shortcut.key < kF1 + kLastF) return true;
  constexpr int kBackSpace = 0xff08, kDelete = 0xffff;
  if (alone && (shortcut.key == kBackSpace || shortcut.key == kDelete)) return true;
  constexpr int kInsert = 0xff63, kHome = 0xff50, kEnd = 0xff57;  // and the arrows and pages between
  return shortcut.shift && (shortcut.key == kInsert || (shortcut.key >= kHome && shortcut.key <= kEnd));
}

std::vector<Shortcut> parse_shortcuts(std::string_view text) {
  std::vector<Shortcut> out;
  while (!text.empty()) {
    const std::string_view one = text.substr(0, text.find(' '));
    text.remove_prefix(std::min(one.size() + 1, text.size()));
    if (const auto shortcut = parse_shortcut(one)) out.push_back(*shortcut);
  }
  return out;
}

std::string text_of(const std::vector<Shortcut> &shortcuts) {
  std::string out;
  for (const Shortcut &one : shortcuts) out += (out.empty() ? "" : " ") + text_of(one);
  return out;
}

std::optional<std::size_t> action_with(std::span<const std::vector<Shortcut>> table, Shortcut pressed) {
  if (pressed.key >= 'A' && pressed.key <= 'Z') pressed.key += 'a' - 'A';
  for (std::size_t i = 0; i < table.size(); ++i)
    if (std::ranges::find(table[i], pressed) != table[i].end()) return i;
  return std::nullopt;
}

void give_keys(std::span<std::vector<Shortcut>> table, std::size_t action, const std::vector<Shortcut> &keys) {
  const std::vector<Shortcut> wanted = keys;  // which may be a part of the table
  for (std::vector<Shortcut> &others : table)
    std::erase_if(others, [&wanted](const Shortcut &one) { return std::ranges::find(wanted, one) != wanted.end(); });
  table[action] = wanted;
}

}  // namespace nde
