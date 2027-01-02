// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "answers.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <sstream>
#include <string_view>

namespace nexo {

namespace {

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r";
  const auto first = text.find_first_not_of(kSpace);
  return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}

// The next word, which is taken away.
std::string_view word(std::string_view &rest) {
  rest = trimmed(rest);
  const std::string_view out = rest.substr(0, rest.find_first_of(" \t"));
  rest.remove_prefix(out.size());
  return out;
}

std::optional<std::pair<std::string, std::string>> key_line(std::string_view line) {
  const auto equals = line.find('=');
  if (equals == std::string_view::npos) return std::nullopt;
  const std::string_view name = trimmed(line.substr(0, equals)), value = trimmed(line.substr(equals + 1));
  if (name.empty() || value.empty() || name.front() == '#' || name.front() == ';') return std::nullopt;
  return std::pair(std::string(name), std::string(value));
}

}  // namespace

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    if (!line.empty()) out.push_back(line);
  return out;
}

ClockAnswer read_clock(const std::string &text) {
  ClockAnswer out;
  for (const std::string &line : lines_of(text)) {
    const auto pair = key_line(line);
    if (!pair) continue;
    const auto &[name, value] = *pair;
    if (name == "Timezone") out.zone = value;
    else if (name == "NTP") out.by_network = value == "yes";
    else if (name == "CanNTP") out.can_network = value == "yes";
    else if (name == "NTPSynchronized") out.exact = value == "yes";
  }
  return out;
}

std::optional<std::string> read_time(const std::string &typed) {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, end = 0;
  if (std::sscanf(typed.c_str(), " %4d-%2d-%2d %2d:%2d %n", &year, &month, &day, &hour, &minute, &end) != 5 ||
      static_cast<std::size_t>(end) != typed.size())
    return std::nullopt;
  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  const std::array<int, 12> days{31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  constexpr int kFirstYear = 1970;
  if (year < kFirstYear || month < 1 || month > 12 || day < 1 || day > days[static_cast<std::size_t>(month) - 1] || hour < 0 || hour > 23 ||
      minute < 0 || minute > 59)
    return std::nullopt;
  std::array<char, 96> out{};
  std::snprintf(out.data(), out.size(), "%04d-%02d-%02d %02d:%02d:00", year, month, day, hour, minute);
  return out.data();
}

PrinterAnswer read_printers(const std::string &text) {
  PrinterAnswer out;
  constexpr std::string_view kUsual = "system default destination: ";
  for (const std::string &line : lines_of(text)) {
    std::string_view rest = line;
    if (rest.starts_with(kUsual)) {
      out.usual = trimmed(rest.substr(kUsual.size()));
    } else if (rest.starts_with("printer ")) {
      word(rest);
      Printer printer{.name = std::string(word(rest))};
      const std::string_view next = word(rest);
      if (next == "now") printer.state = Printer::State::Printing;
      else if (next == "disabled") printer.state = Printer::State::Stopped;
      if (!printer.name.empty()) out.printers.push_back(std::move(printer));
    } else if (line.front() != ' ' && line.front() != '\t') {
      // "Laser-12   user   1024   date"; the number is after the last line.
      const std::string id(word(rest)), who(word(rest));
      const auto dash = id.rfind('-');
      if (dash != std::string::npos && dash > 0 && dash + 1 < id.size() && !who.empty() &&
          std::all_of(id.begin() + static_cast<std::ptrdiff_t>(dash) + 1, id.end(), [](char c) { return c >= '0' && c <= '9'; }))
        out.jobs.emplace_back(id, who);
    }
  }
  return out;
}

ProfileAnswer read_profiles(const std::string &text) {
  ProfileAnswer out;
  for (const std::string &line : lines_of(text)) {
    // "* balanced:" and "  performance:"; deeper are facts about them.
    if (line.size() < 4 || line.back() != ':' || (line[0] != '*' && line[0] != ' ') || line[1] != ' ' || line[2] == ' ') continue;
    out.names.push_back(line.substr(2, line.size() - 3));
    if (line[0] == '*') out.now = out.names.back();
  }
  std::ranges::reverse(out.names);  // the most saving one first
  return out;
}

KeyLines read_keys(const std::string &text) {
  KeyLines out;
  for (const std::string &line : lines_of(text))
    if (auto pair = key_line(line)) out.push_back(std::move(*pair));
  return out;
}

KeyLines keys_section(const std::string &text) {
  std::string inside;
  bool ours = false;
  for (const std::string &line : lines_of(text)) {
    const std::string_view clean = trimmed(line);
    if (clean.starts_with('[')) ours = clean == "[keys]";
    else if (ours) inside += line + "\n";
  }
  return read_keys(inside);
}

}  // namespace nexo
