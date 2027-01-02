// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "backdrop.hpp"

#include <NTK/N_Relief.H>
#include <NTK/n_draw.H>

#include <array>
#include <cmath>
#include <numbers>
#include <random>

namespace nde {

namespace {

constexpr double kHeight = 800;  // the patterns are made for a screen this high

// How much of the colour is in the ground, and in the shapes on it.
struct Strength {
  float ground, shape;
};
Strength strength() { return N_Relief::is_dark() ? Strength{0.20F, 0.34F} : Strength{0.16F, 0.30F}; }

N_Color full(Hue hue) {
  return hue == Hue::Plain ? N_Relief::rgb(RELIEF_TEXT_MUTED) : static_cast<N_Color>(info(hue).rgb << 8);
}

// Shapes of the same picture every time: std's distributions differ between
// libraries, so only the generator is used.
class Chance {
 public:
  double operator()(double from, double to) {
    constexpr double kMost = 4294967295.0;
    return from + (to - from) * static_cast<double>(numbers_() & 0xffffffffU) / kMost;
  }

 private:
  std::mt19937 numbers_{8};
};

class Painter {
 public:
  Painter(Hue hue, int x, int y, int w, int h)
      : ground_(ground_colour(hue)), colour_(full(hue)), x_(x), y_(y), scale_(h / kHeight),
        width_(w / scale_) {}

  void draw(Pattern pattern) {
    switch (pattern) {
      case Pattern::Plain: break;
      case Pattern::Waves: waves(); break;
      case Pattern::Ribbons: ribbons(); break;
      case Pattern::Rings: rings(); break;
      case Pattern::Triangles: triangles(); break;
      case Pattern::Hexagons: hexagons(); break;
      case Pattern::Flowers: flowers(); break;
      case Pattern::Confetti: confetti(); break;
    }
  }

 private:
  void ink(double amount) {
    n_color(N_Relief::mix(ground_, colour_, static_cast<float>(amount) * strength().shape));
  }
  void corner(double x, double y) { n_vertex(x_ + x * scale_, y_ + y * scale_); }
  void disc(double x, double y, double r) {
    n_begin_polygon();
    n_circle(x_ + x * scale_, y_ + y * scale_, r * scale_);
    n_end_polygon();
  }
  void polygon(double x, double y, double r, int corners, double turn) {
    n_begin_polygon();
    for (int i = 0; i < corners; ++i) {
      const double a = turn + 2 * std::numbers::pi * i / corners;
      corner(x + r * std::cos(a), y + r * std::sin(a));
    }
    n_end_polygon();
  }

  void waves() {
    constexpr int kWaves = 6;
    for (int i = 0; i < kWaves; ++i) {
      ink(0.25 + 0.75 * i / (kWaves - 1));
      const double top = 250 + 95 * i, high = 60 - 5 * i, length = 620 + 130 * (i % 3);
      n_begin_complex_polygon();
      corner(0, kHeight);
      for (double x = 0; x <= width_ + 8; x += 8)
        corner(x, top + high * std::sin(x / length * 2 * std::numbers::pi + i * 1.9) +
                      high / 3 * std::sin(x / length * 5 + i));
      corner(width_ + 8, kHeight);
      n_end_complex_polygon();
    }
  }

  void ribbons() {
    constexpr int kRibbons = 7;
    for (int i = 0; i < kRibbons; ++i) {
      ink(0.3 + 0.7 * ((i * 3) % kRibbons) / (kRibbons - 1));
      const auto middle = [&](double x) {
        return 130 + 90 * i + 170 * std::sin(x / 520 + i * 0.55) * std::cos(x / 1300 + i * 0.2);
      };
      const auto half = [&](double x) { return 9 + 24 * std::abs(std::sin(x / 430 + i)); };
      n_begin_complex_polygon();
      for (double x = -8; x <= width_ + 8; x += 8) corner(x, middle(x) - half(x));
      for (double x = width_ + 8; x >= -8; x -= 8) corner(x, middle(x) + half(x));
      n_end_complex_polygon();
    }
  }

  void rings() {
    Chance chance;
    for (double x = 60; x < width_ + 200; x += 210) {
      const double y = chance(40, kHeight), r = chance(90, 240);
      const int count = static_cast<int>(r / 28);
      for (int i = 0; i < count; ++i) {  // each covers the middle of the one before
        const double size = r * (count - i) / count;
        ink(0.35 + 0.65 * i / count);
        disc(x, y, size);
        n_color(ground_);
        disc(x, y, size - 9);
      }
    }
  }

  void triangles() {
    constexpr double kSide = 130;
    const double high = kSide * std::sqrt(3) / 2;
    Chance chance;
    for (int row = 0; row * high < kHeight; ++row)
      for (int i = -1; i * kSide / 2 < width_; ++i) {
        const double x = i * kSide / 2, y = row * high;
        const bool up = (row + i) % 2 == 0;
        ink(chance(0, 1) * (0.2 + 0.8 * y / kHeight));
        n_begin_polygon();
        corner(x, up ? y + high : y);
        corner(x + kSide, up ? y + high : y);
        corner(x + kSide / 2, up ? y : y + high);
        n_end_polygon();
      }
  }

  void hexagons() {
    constexpr double kRadius = 62, kSeam = 4;
    const double wide = kRadius * std::sqrt(3);
    Chance chance;
    for (int row = 0; row * kRadius * 1.5 < kHeight + kRadius; ++row)
      for (int i = 0; i * wide < width_ + wide; ++i) {
        const double much = chance(-0.6, 1);
        if (much <= 0) continue;
        ink(much);
        polygon(i * wide + (row % 2 ? wide / 2 : 0), row * kRadius * 1.5, kRadius - kSeam, 6,
                std::numbers::pi / 6);
      }
  }

  void flowers() {
    Chance chance;
    for (double x = 70; x < width_ + 120; x += 95) {
      const double y = chance(60, kHeight - 20), r = chance(38, 115), turn = chance(0, 1.2);
      const double much = chance(0.3, 0.8);
      constexpr int kPetals = 6;
      ink(much);
      for (int i = 0; i < kPetals; ++i) {
        const double a = turn + 2 * std::numbers::pi * i / kPetals;
        disc(x + r * 0.62 * std::cos(a), y + r * 0.62 * std::sin(a), r * 0.36);
      }
      ink(much + 0.2);
      disc(x, y, r * 0.34);
    }
  }

  void confetti() {
    Chance chance;
    const int count = static_cast<int>(width_ * kHeight / 6500);
    for (int i = 0; i < count; ++i) {
      const double x = chance(0, width_), y = chance(0, kHeight), r = chance(5, 20);
      const double turn = chance(0, 3);
      ink(chance(0.25, 1));
      if (i % 3 == 0) disc(x, y, r);
      else polygon(x, y, r * 1.2, i % 3 == 1 ? 3 : 4, turn);
    }
  }

  N_Color ground_, colour_;
  int x_, y_;
  double scale_, width_;
};

}  // namespace

unsigned ground_colour(Hue hue) {
  const N_Color ground = N_Relief::rgb(RELIEF_GROUND);
  return hue == Hue::Plain ? ground : N_Relief::mix(ground, full(hue), strength().ground);
}

void draw_pattern(Pattern pattern, Hue hue, int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  n_push_clip(x, y, w, h);
  n_rectf(x, y, w, h, ground_colour(hue));
  Painter(hue, x, y, w, h).draw(pattern);
  n_pop_clip();
}

Backdrop::~Backdrop() { drop(); }

void Backdrop::drop() {
  if (picture_) n_delete_offscreen(picture_);
  picture_ = {};
}

void Backdrop::prepare(Pattern pattern, Hue hue, int w, int h) {
  const unsigned ground = ground_colour(hue);  // another one in another theme
  if (picture_ && pattern == pattern_ && hue == hue_ && w == w_ && h == h_ && ground == ground_)
    return;
  drop();
  pattern_ = pattern;
  hue_ = hue;
  ground_ = ground;
  w_ = w;
  h_ = h;
  if (w <= 0 || h <= 0) return;
  picture_ = n_create_offscreen(w + kSpare, h);
  if (!picture_) return;
  n_begin_offscreen(picture_);
  draw_pattern(pattern, hue, 0, 0, w + kSpare, h);
  n_end_offscreen();
}

void Backdrop::draw(int x, int y, int w, int h) const {
  if (picture_) n_copy_offscreen(x, y, w, h, picture_, x + shift_, y);
  else n_rectf(x, y, w, h, ground_);
}

}  // namespace nde
