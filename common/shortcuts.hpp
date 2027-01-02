// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Keys for what a program can do, as they are written in configurations.
// Without the toolkit; the numbers of the keys are those of X, which NTK uses too.
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct Shortcut {
  int key = 0;  // a keysym, small letters
  bool control = false, shift = false, alt = false;
  bool operator==(const Shortcut &) const = default;
};
// "Ctrl+Shift+T"; nullopt if it isn't one. Not translated: it is for the configuration.
std::optional<Shortcut> parse_shortcut(std::string_view text);
std::string text_of(const Shortcut &shortcut);
// Not a key that is needed for writing. `alone`: Delete and BackSpace may be
// taken by themselves, by a program that is not about text.
bool fits(const Shortcut &shortcut, bool alone = false);

// Several, with spaces between.
std::vector<Shortcut> parse_shortcuts(std::string_view text);
std::string text_of(const std::vector<Shortcut> &shortcuts);

// For a table with the keys of each action: which one has this key...
std::optional<std::size_t> action_with(std::span<const std::vector<Shortcut>> table, Shortcut pressed);
// ...and giving keys to one, which every other one loses.
void give_keys(std::span<std::vector<Shortcut>> table, std::size_t action, const std::vector<Shortcut> &keys);

}  // namespace nde
