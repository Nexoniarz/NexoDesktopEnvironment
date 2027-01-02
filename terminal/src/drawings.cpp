// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "drawings.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "vt/cell.hpp"

namespace nexo {

namespace {

constexpr std::uint8_t kFull = 255;

void fill(Mask &mask, int x, int y, int w, int h, std::uint8_t value = kFull) {
  const int right = std::min(x + w, mask.w), bottom = std::min(y + h, mask.h);
  for (int row = std::max(y, 0); row < bottom; ++row)
    for (int column = std::max(x, 0); column < right; ++column)
      mask.pixels[static_cast<std::size_t>(row * mask.w + column)] = value;
}

// Smooth edges for everything that `inside` says is a part of the shape.
template <typename Inside>
void shape(Mask &mask, const Inside &inside) {
  constexpr int kFine = 4;
  for (int y = 0; y < mask.h; ++y)
    for (int x = 0; x < mask.w; ++x) {
      int hits = 0;
      for (int i = 0; i < kFine * kFine; ++i)
        hits += inside(x + (i % kFine + 0.5) / kFine, y + (i / kFine + 0.5) / kFine);
      auto &pixel = mask.pixels[static_cast<std::size_t>(y * mask.w + x)];
      pixel = std::max(pixel, static_cast<std::uint8_t>(hits * kFull / (kFine * kFine)));
    }
}

// Lines from the middle of the place to its sides, single or double.
void draw_box(Mask &mask, const unsigned char *lines, int line) {
  constexpr int kLight = 1, kHeavy = 2, kDouble = 3;
  const int gap = std::max(line, 1);  // from the middle to each of a double line
  const auto thick = [&](int kind) { return kind == kHeavy ? 2 * line + 1 : kind == 0 ? 0 : line; };
  for (int side = 0; side < 4; ++side) {  // up, right, down, left
    const int kind = lines[side];
    if (kind == 0) continue;
    const bool vertical = side % 2 == 0, forward = side == 1 || side == 2;
    // Beside this one: towards the start (left or up) and the end (right or down).
    const int first = vertical ? lines[3] : lines[0], second = vertical ? lines[1] : lines[2];
    const int opposite = lines[(side + 2) % 4];
    const int length = vertical ? mask.h : mask.w, across = vertical ? mask.w : mask.h;
    const int middle = length / 2, centre = across / 2;
    // From `start` beyond the middle, as seen in this line's direction.
    const auto put = [&](int offset, int start, int width) {
      const int joint = std::max({thick(first), thick(second), line});
      const int from = forward ? middle + start - joint / 2 : 0;
      const int to = forward ? length : middle - start - joint / 2 + joint;
      const int at = centre + offset - width / 2;
      if (vertical) fill(mask, at, from, width, to - from);
      else fill(mask, from, at, to - from, width);
    };
    if (kind != kDouble) {
      int start = 0;
      if (!opposite && first == kDouble && second == kDouble) start = gap + 1;
      else if (!opposite && (first == kDouble || second == kDouble)) start = -gap - 1;
      put(0, start, thick(kind == kLight ? kLight : kHeavy));
      continue;
    }
    for (const bool towards_first : {true, false}) {
      const int near = towards_first ? first : second, far = towards_first ? second : first;
      int start = 0;
      if (near == kDouble) start = gap + 1;
      else if (far == kDouble && !opposite) start = -gap - 1;
      put(towards_first ? -gap - 1 : gap + 1, start, line);
    }
  }
}

// The other box drawings: dashes, round corners, diagonals.
void draw_special_box(Mask &mask, char32_t c, int line) {
  const double w = mask.w, h = mask.h, half = std::max(line, 1) / 2.0;
  if (c >= U'╭' && c <= U'╰') {
    // Quarters of a circle that meet the straight lines.
    const bool right = c == U'╭' || c == U'╰', down = c == U'╭' || c == U'╮';
    const double cx = mask.w / 2 - line / 2 + half, cy = mask.h / 2 - line / 2 + half;
    const double radius = std::min(w, h) / 2;
    const double ox = right ? cx + radius : cx - radius, oy = down ? cy + radius : cy - radius;
    shape(mask, [&](double x, double y) {
      const bool past_x = right ? x >= ox : x <= ox, past_y = down ? y >= oy : y <= oy;
      if (past_x && past_y) return false;
      if (past_x) return std::abs(y - cy) <= half;
      if (past_y) return std::abs(x - cx) <= half;
      return std::abs(std::hypot(x - ox, y - oy) - radius) <= half;
    });
    return;
  }
  if (c >= U'╱' && c <= U'╳') {
    const double length = std::hypot(w, h);
    shape(mask, [&](double x, double y) {
      const bool rising = std::abs(x * h + y * w - w * h) / length <= half;
      const bool falling = std::abs(x * h - y * w) / length <= half;
      return (c != U'╲' && rising) || (c != U'╱' && falling);
    });
    return;
  }
  // ┄┅┆┇┈┉┊┋ have three and four parts, ╌╍╎╏ two.
  const bool two = c >= U'╌';
  const auto i = static_cast<int>(two ? c - U'╌' : c - U'┄');
  const int parts = two ? 2 : i < 4 ? 3 : 4, thick = i % 2 ? 2 * line + 1 : line;
  const bool vertical = i % 4 >= 2;
  const int length = vertical ? mask.h : mask.w;
  for (int k = 0; k < parts; ++k) {
    const int from = length * k / parts, to = length * (k + 1) / parts;
    const int gap = std::max((to - from) / 3, 1);
    if (vertical) fill(mask, mask.w / 2 - thick / 2, from + gap / 2, thick, to - from - gap);
    else fill(mask, from + gap / 2, mask.h / 2 - thick / 2, to - from - gap, thick);
  }
}

void draw_block(Mask &mask, char32_t c) {
  const int w = mask.w, h = mask.h, i = static_cast<int>(c - U'▀');
  const auto part = [](int whole, int eighths) { return (whole * eighths + 4) / 8; };
  if (c == U'▀') return fill(mask, 0, 0, w, part(h, 4));
  if (c <= U'█') return fill(mask, 0, h - part(h, i), w, part(h, i));
  if (c <= U'▏') return fill(mask, 0, 0, std::max(part(w, 16 - i), 1), h);
  if (c == U'▐') return fill(mask, part(w, 4), 0, w, h);
  if (c <= U'▓') return fill(mask, 0, 0, w, h, static_cast<std::uint8_t>((i - 0x10) * 64));
  if (c == U'▔') return fill(mask, 0, 0, w, std::max(part(h, 1), 1));
  if (c == U'▕') return fill(mask, w - std::max(part(w, 1), 1), 0, w, h);
  // Quarters: 1 top left, 2 top right, 4 bottom left, 8 bottom right.
  constexpr unsigned char kQuarters[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14};
  const unsigned quarters = kQuarters[c - U'▖'];
  const int middle = part(w, 4), half = part(h, 4);
  if (quarters & 1U) fill(mask, 0, 0, middle, half);
  if (quarters & 2U) fill(mask, middle, 0, w, half);
  if (quarters & 4U) fill(mask, 0, half, middle, h);
  if (quarters & 8U) fill(mask, middle, half, w, h);
}

void draw_braille(Mask &mask, char32_t c) {
  const unsigned dots = c & 0xffU;
  constexpr int kColumn[] = {0, 0, 0, 1, 1, 1, 0, 1}, kRow[] = {0, 1, 2, 0, 1, 2, 3, 3};
  const double radius = std::max(std::min(mask.w / 2.0, mask.h / 4.0) * 0.32, 0.7);
  shape(mask, [&](double x, double y) {
    for (int i = 0; i < 8; ++i)
      if (dots >> i & 1U &&
          std::hypot(x - mask.w * (0.25 + 0.5 * kColumn[i]), y - mask.h * (0.125 + 0.25 * kRow[i])) <= radius)
        return true;
    return false;
  });
}

// The arrows that prompts are made of (Powerline).
void draw_arrow(Mask &mask, char32_t c, int line) {
  const double w = mask.w, h = mask.h;
  const bool left = c >= 0xe0b2, thin = c % 2 == 1;
  shape(mask, [&](double x, double y) {
    const double edge = w * (1 - std::abs(2 * y / h - 1)), at = left ? w - x : x;
    return thin ? std::abs(at - edge) <= line * 0.8 : at <= edge;
  });
}

}  // namespace

bool is_drawing(char32_t c) {
  return (c >= 0x2500 && c < 0x25a0) || (c >= 0x2800 && c < 0x2900) || (c >= 0xe0b0 && c <= 0xe0b3);
}

Mask draw(char32_t c, int width, int height, int line) {
  Mask mask(width, height);
  if (const unsigned char *lines = vt::box_lines(c)) draw_box(mask, lines, line);
  else if (c < 0x2580) draw_special_box(mask, c, line);
  else if (c < 0x25a0) draw_block(mask, c);
  else if (c < 0x2900) draw_braille(mask, c);
  else draw_arrow(mask, c, line);
  return mask;
}

Mask draw_wave(int width, int height, int line) {
  Mask mask(width, height);
  const double middle = height / 2.0, swing = std::max((height - line) / 2.0, 0.5);
  shape(mask, [&](double x, double y) {
    return std::abs(y - middle - swing * std::sin(2 * std::numbers::pi * x / width)) <= line * 0.7;
  });
  return mask;
}

}  // namespace nexo
