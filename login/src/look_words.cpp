// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "look_words.hpp"

#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "colours.hpp"

namespace nexo {

std::string look_of_settings(const std::string &text) {
  const std::map<std::string, std::set<std::string>, std::less<>> known{
      {"theme", {"light", "dark", "oled"}},
      {"accent", {"mono", "blue", "signal", "green", "violet", "rose"}},
      {"corners", {"square", "soft", "round"}},
      {"wallpaper-colour", {"none", "blue", "green", "amber", "orange", "red", "rose", "violet"}}};
  std::map<std::string, std::string> found{{"theme", "light"}, {"accent", "blue"}, {"corners", "round"}, {"wallpaper-colour", "blue"}};
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    const auto equals = line.find('=');
    if (equals == std::string::npos) continue;
    const auto it = known.find(line.substr(0, equals));
    const std::string word = line.substr(equals + 1);
    if (it != known.end() && (it->second.contains(word) || (it->first == "accent" && nde::read_rgb(word)))) found[it->first] = word;
  }
  return found["theme"] + " " + found["accent"] + " " + found["corners"] + " " + found["wallpaper-colour"];
}

}  // namespace nexo
