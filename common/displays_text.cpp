// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "displays.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <utility>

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
  const bool primary = text.starts_with('p');
  if (primary) text.remove_prefix(1);
  int scale = display.scale;
  if (text.starts_with('s')) {
    text.remove_prefix(1);
    if (!take(text, scale, "")) return false;
  }
  constexpr int kLeastScale = 25, kMostScale = 400;
  if (!text.empty() || scale < kLeastScale || scale > kMostScale || x < 0 || y < 0 || x > kFarthest || y > kFarthest || turn < 0 ||
      turn > 270 || turn % 90 != 0)
    return false;
  const auto known = std::ranges::find_if(display.modes, [&](const DisplayMode &m) {
    return m.width == mode.width && m.height == mode.height && m.millihertz == mode.millihertz;
  });
  if (known == display.modes.end()) return false;
  display.on = true;
  display.primary = primary;
  display.scale = scale;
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
           std::to_string(d.turn) + (d.primary ? "p" : "") + "s" + std::to_string(d.scale);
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
  stretch_all(now);
  displays = std::move(now);
  return true;
}

int largest_scale(const std::vector<Display> &displays) {
  int out = 0;
  for (const Display &d : displays)
    if (d.on) out = std::max(out, d.scale);
  constexpr int kUsual = 100;
  return out > 0 ? out : kUsual;
}

void stretch_all(std::vector<Display> &displays) {
  const std::int64_t largest = largest_scale(displays);
  for (Display &d : displays)
    // Rounded down: a little more would be one more row of pixels.
    d.stretch = d.on ? static_cast<std::int32_t>(largest * Display::kNoStretch / d.scale) : Display::kNoStretch;
}

void attach(std::vector<Display> &displays, std::size_t moved) {
  stretch_all(displays);
  if (moved >= displays.size() || !displays[moved].on) return;
  Display &d = displays[moved];
  const int w = d.width(), h = d.height();
  const auto covers = [&](int x, int y) {
    for (std::size_t i = 0; i < displays.size(); ++i) {
      const Display &o = displays[i];
      if (i != moved && o.on && x < o.x + o.width() && o.x < x + w && y < o.y + o.height() && o.y < y + h) return true;
    }
    return false;
  };
  // Along an edge: a quarter stays beside it, and ends that nearly meet do.
  const auto slide = [](int at, int size, int other, int other_size) {
    constexpr int kPart = 4, kNear = 10;
    const int share = std::min(size, other_size) / kPart;
    for (const int end : {other, other + other_size - size})
      if (std::abs(at - end) < std::min(size, other_size) / kNear) return end;
    return std::clamp(at, other - size + share, other + other_size - share);
  };
  int best_x = d.x, best_y = d.y;
  long best = std::numeric_limits<long>::max();
  for (std::size_t i = 0; i < displays.size(); ++i) {
    const Display &o = displays[i];
    if (i == moved || !o.on) continue;
    const int x = slide(d.x, w, o.x, o.width()), y = slide(d.y, h, o.y, o.height());
    const std::array<std::pair<int, int>, 4> places{
        {{x, o.y - h}, {x, o.y + o.height()}, {o.x - w, y}, {o.x + o.width(), y}}};
    for (const auto &[px, py] : places) {
      const long far = std::labs(static_cast<long>(px) - d.x) + std::labs(static_cast<long>(py) - d.y);
      if (far >= best || covers(px, py)) continue;
      best = far;
      best_x = px;
      best_y = py;
    }
  }
  d.x = best_x;
  d.y = best_y;
}

void settle(std::vector<Display> &displays) {
  stretch_all(displays);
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
