// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "displays.hpp"

#include <algorithm>
#include <charconv>
#include <limits>

namespace nde {

namespace {

// Takes a number, and the text after it if there has to be one, from the front.
bool take(std::string_view &from, int &number, std::string_view after) {
  if (from.starts_with('+')) from.remove_prefix(1);
  const auto [end, error] = std::from_chars(from.data(), from.data() + from.size(), number);
  if (error != std::errc()) return false;
  from.remove_prefix(static_cast<std::size_t>(end - from.data()));
  if (!from.starts_with(after)) return false;
  from.remove_prefix(after.size());
  return true;
}

bool read_display(std::string_view text, Display &display) {
  if (text == "off") {
    display.on = display.primary = false;
    return true;
  }
  DisplayMode mode;
  int x = 0, y = 0, turn = 0;
  if (!take(text, mode.width, "x") || !take(text, mode.height, "@") || !take(text, mode.millihertz, "+") ||
      !take(text, x, "+") || !take(text, y, "t") || !take(text, turn, ""))
    return false;
  constexpr int kFarthest = 32767;  // of X11's coordinates
  if ((text != "p" && !text.empty()) || x < 0 || y < 0 || x > kFarthest || y > kFarthest || turn < 0 ||
      turn > 270 || turn % 90 != 0)
    return false;
  const auto known = std::ranges::find_if(display.modes, [&](const DisplayMode &m) {
    return m.width == mode.width && m.height == mode.height && m.millihertz == mode.millihertz;
  });
  if (known == display.modes.end()) return false;
  display.on = true;
  display.primary = text == "p";
  display.x = x;
  display.y = y;
  display.turn = turn;
  display.mode = *known;
  return true;
}

}  // namespace

std::string displays_text(const std::vector<Display> &displays) {
  std::string out;
  for (const Display &d : displays) {
    if (!out.empty()) out += ';';
    out += d.name + "=";
    if (!d.on) {
      out += "off";
      continue;
    }
    out += std::to_string(d.mode.width) + "x" + std::to_string(d.mode.height) + "@" +
           std::to_string(d.mode.millihertz) + "+" + std::to_string(d.x) + "+" + std::to_string(d.y) + "t" +
           std::to_string(d.turn) + (d.primary ? "p" : "");
  }
  return out;
}

bool read_displays(std::string_view text, std::vector<Display> &displays) {
  std::vector<Display> now = displays;
  std::size_t read = 0;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find(';'), text.size());
    const std::string_view part = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    const std::size_t equals = part.find('=');
    if (equals == std::string_view::npos) return false;
    const auto it = std::ranges::find(now, part.substr(0, equals), &Display::name);
    if (it == now.end() || !read_display(part.substr(equals + 1), *it)) return false;
    ++read;
  }
  if (read != now.size() || std::ranges::none_of(now, &Display::on)) return false;
  displays = std::move(now);
  return true;
}

void settle(std::vector<Display> &displays) {
  int left = std::numeric_limits<int>::max(), top = left;
  for (const Display &d : displays)
    if (d.on) {
      left = std::min(left, d.x);
      top = std::min(top, d.y);
    }
  for (Display &d : displays) {
    d.x = d.on ? d.x - left : 0;
    d.y = d.on ? d.y - top : 0;
  }
}

}  // namespace nde
