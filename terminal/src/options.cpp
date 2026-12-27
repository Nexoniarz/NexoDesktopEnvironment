// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "options.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>

#include "lines.hpp"

namespace nexo {

namespace {

constexpr const char *kFile = "terminal.conf";
constexpr std::string_view kShapes[] = {"block", "underline", "bar"};

void read_number(const std::string &text, int from, int to, int &number) {
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error == std::errc() && end == text.data() + text.size()) number = std::clamp(value, from, to);
}

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r";
  const std::size_t first = text.find_first_not_of(kSpace);
  return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(kSpace) + 1 - first);
}

}  // namespace

void Options::load() {
  nde::read_lines(nde::config_file(kFile), [this](std::string_view key, const std::string &text) {
    const std::string_view name = trimmed(key);
    const std::string value(trimmed(text));
    if (name == "font" && !value.empty()) font = value;
    if (name == "font-size") read_number(value, kSmallest, kLargest, font_size);
    if (name == "colours") colours = value;
    if (name == "history") read_number(value, 0, kMostHistory, history);
    if (name == "cursor-blinks") cursor_blinks = value == "yes";
    if (name == "cursor")
      for (std::size_t i = 0; i < std::size(kShapes); ++i)
        if (value == kShapes[i]) cursor = static_cast<vt::CursorForm>(i);
  });
}

bool Options::save() const {
  return nde::write_file(nde::config_file(kFile),
                         "# NexoTerminal; also changed by its preferences\n"
                         "font = " + font + "\nfont-size = " + std::to_string(font_size) +
                             "\ncolours = " + colours + "\nhistory = " + std::to_string(history) + "\ncursor = " +
                             std::string(kShapes[static_cast<std::size_t>(cursor)]) +
                             "\ncursor-blinks = " + (cursor_blinks ? "yes" : "no") + "\n");
}

}  // namespace nexo
