// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "look_words.hpp"

#include <sstream>
#include <string_view>
#include <vector>

#include "colours.hpp"

namespace nexo {

namespace {

struct Word {
  std::string_view key;
  std::vector<std::string_view> known;  // the first one is the usual one
};

const std::vector<Word> &known_words() {
  static const std::vector<Word> words{
      {"theme", {"light", "dark", "oled"}},
      {"accent", {"blue", "mono", "signal", "green", "violet", "rose"}},
      {"corners", {"round", "square", "soft"}},
      {"wallpaper-colour", {"blue", "none", "green", "amber", "orange", "red", "rose", "violet"}},
      {"wallpaper-pattern", {"waves", "plain", "ribbons", "rings", "triangles", "hexagons", "flowers", "confetti"}},
      {"wallpaper-fit", {"fill", "fit", "center", "stretch", "tile"}},
      {"lock-blur", {"yes", "no"}}};
  return words;
}

// The last line with this name counts, as for the program that writes them.
std::string value_of(const std::string &text, std::string_view key) {
  std::string out;
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);)
    if (const auto equals = line.find('='); equals != std::string::npos && line.substr(0, equals) == key) out = line.substr(equals + 1);
  return out;
}

}  // namespace

std::string look_of_settings(const std::string &text) {
  const std::string background = value_of(text, "lock-background");
  std::string out;
  for (const Word &word : known_words()) {
    std::string value = value_of(text, word.key);
    if (word.key == "wallpaper-pattern" && background == "colour") value = "plain";
    if (word.key == "wallpaper-fit" && background == "picture") value = "fill";  // the other one is for the desktop's
    bool good = word.key == "accent" && nde::read_rgb(value);
    for (const std::string_view known : word.known) good = good || value == known;
    if (!out.empty()) out += ' ';
    out += good ? value : std::string(word.known.front());
  }
  return out;
}

std::string look_of_words(const std::string &words) {
  std::istringstream in(words);
  std::string text;
  for (const Word &word : known_words())
    if (std::string value; in >> value) text.append(word.key).append("=").append(value).append("\n");
  return look_of_settings(text);
}

std::string picture_of_settings(const std::string &text) {
  const std::string background = value_of(text, "lock-background");
  if (background == "colour") return {};
  const std::string file = value_of(text, background == "picture" ? "lock-picture" : "wallpaper");
  return file.starts_with('/') ? file : std::string();
}

std::string settings_for_login(const std::string &text) {
  return value_of(text, "lock-at-login") == "no" ? text + "\nlock-background=colour\n" : text;
}

}  // namespace nexo
