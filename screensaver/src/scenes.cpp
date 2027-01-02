// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "scenes.hpp"

#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <numbers>
#include <random>
#include <vector>

#include "colours.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "wallpaper.hpp"
#include "wallpaper_list.hpp"

namespace nde {

namespace {

constexpr double kTurn = 2 * std::numbers::pi;
constexpr N_Color kNight = 0x0b0d1a00;  // behind most of them: dark, and not quite black
constexpr std::array kBright{Hue::Blue, Hue::Violet, Hue::Rose, Hue::Orange, Hue::Amber, Hue::Green};

N_Color colour_of(Hue hue) { return static_cast<N_Color>(info(hue).rgb << 8); }
N_Color faded(N_Color colour, double amount) { return N_Relief::mix(kNight, colour, static_cast<float>(std::clamp(amount, 0.0, 1.0))); }

// From one bright colour to the next and around, as `at` grows by one for each.
N_Color wandering(double at) {
  const double whole = std::floor(at);
  const auto count = static_cast<long>(kBright.size());
  const auto one = static_cast<std::size_t>(((static_cast<long>(whole) % count) + count) % count);
  return N_Relief::mix(colour_of(kBright[one]), colour_of(kBright[(one + 1) % kBright.size()]), static_cast<float>(at - whole));
}

// Always the same for the same numbers, from 0 to 1 (splitmix64).
double chance(std::uint64_t which, std::uint64_t of) {
  std::uint64_t z = (which * 0x10001 + of + 1) * 0x9e3779b97f4a7c15U;
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9U;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebU;
  z ^= z >> 31;
  return static_cast<double>(z >> 11) / static_cast<double>(1ULL << 53);
}

double part(double value) { return value - std::floor(value); }

void disc(double x, double y, double r) {
  n_begin_polygon();
  n_circle(x, y, r);
  n_end_polygon();
}

void night(int x, int y, int w, int h) { n_rectf(x, y, w, h, kNight); }

class Ribbons : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    constexpr int kRibbons = 7;
    const double high = h, step = std::max(w / 120.0, 2.0);
    for (int i = 0; i < kRibbons; ++i) {
      const double slow = t * (0.10 + 0.02 * i);
      n_color(faded(wandering(t / 20 + i * 0.5), 0.35 + 0.55 * ((i * 3) % kRibbons) / (kRibbons - 1)));
      const auto middle = [&](double at) {
        const double u = at / high;
        return y + high * (0.14 + 0.12 * i + 0.17 * std::sin(u * 2.1 + i * 0.55 + slow) * std::cos(u * 0.8 + i * 0.2 - slow / 2));
      };
      const auto half = [&](double at) { return high * (0.010 + 0.028 * std::abs(std::sin(at / high * 1.7 + i - slow))); };
      n_begin_complex_polygon();
      for (double at = -step; at <= w + step; at += step) n_vertex(x + at, middle(at) - half(at));
      for (double at = w + step; at >= -step; at -= step) n_vertex(x + at, middle(at) + half(at));
      n_end_complex_polygon();
    }
  }
};

class Bubbles : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    constexpr std::uint64_t kBubbles = 42;
    for (std::uint64_t i = 0; i < kBubbles; ++i) {
      const double near = 0.25 + 0.75 * static_cast<double>(i) / kBubbles;  // the later ones are in front
      const double r = h * (0.02 + 0.07 * chance(i, 0)) * near;
      const double way = part(chance(i, 1) + t * (0.02 + 0.03 * near));
      const double left = x + w * chance(i, 2) + h * 0.03 * std::sin(t * 0.6 + kTurn * chance(i, 3));
      const double top = y + h + r - way * (h + 2 * r);
      const N_Color colour = colour_of(kBright[i % kBright.size()]);
      n_color(faded(colour, 0.25 + 0.6 * near));
      disc(left, top, r);
      n_color(faded(colour, 0.15 + 0.45 * near));
      disc(left, top, r * 0.86);
      n_color(N_Relief::mix(faded(colour, 0.25 + 0.6 * near), NTK_WHITE, 0.55F));
      disc(left - r * 0.38, top - r * 0.38, r * 0.14);
    }
  }
};

class Stars : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    constexpr std::uint64_t kStars = 800;
    const double middle_x = x + w / 2.0, middle_y = y + h / 2.0;
    for (std::uint64_t i = 0; i < kStars; ++i) {
      const double far = 1 - part(chance(i, 0) + t * 0.05);  // 1 is the farthest
      constexpr double kNearest = 0.03;
      if (far < kNearest) continue;
      const double left = middle_x + (chance(i, 1) - 0.5) * w * 0.9 / far, top = middle_y + (chance(i, 2) - 0.5) * h * 0.9 / far;
      const double r = std::max(h * 0.0018 / far, 0.5);
      if (left < x - r || left > x + w + r || top < y - r || top > y + h + r) continue;
      const N_Color light = N_Relief::mix(NTK_WHITE, colour_of(kBright[i % kBright.size()]), 0.35F);
      n_color(faded(light, 1.15 - far));
      if (r < 1) n_point(static_cast<int>(left), static_cast<int>(top));
      else disc(left, top, r);
    }
  }
};

class Fireworks : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    constexpr double kEvery = 0.5, kLife = 3.2, kRise = 0.9;  // seconds
    for (auto k = static_cast<std::int64_t>(std::max((t - kLife) / kEvery, 0.0)); static_cast<double>(k) * kEvery <= t; ++k) {
      const auto one = static_cast<std::uint64_t>(k);
      const double age = t - static_cast<double>(k) * kEvery;
      const double left = x + w * (0.12 + 0.76 * chance(one, 1)), top = y + h * (0.14 + 0.36 * chance(one, 2));
      const N_Color colour = colour_of(kBright[static_cast<std::size_t>(chance(one, 3) * kBright.size()) % kBright.size()]);
      if (age < kRise) {  // on its way up, slower and slower
        const double rest = (1 - age / kRise) * (1 - age / kRise);
        n_color(faded(NTK_WHITE, 0.8));
        disc(left, top + (y + h - top) * rest, h * 0.0035);
        continue;
      }
      const double since = (age - kRise) / (kLife - kRise), reach = h * (0.13 + 0.14 * chance(one, 4));
      if (since > 1) continue;
      constexpr std::uint64_t kSparks = 72;
      for (std::uint64_t i = 0; i < kSparks; ++i) {
        const double angle = kTurn * chance(one, 10 + 2 * i), far = reach * std::sqrt(chance(one, 11 + 2 * i));
        constexpr int kTrail = 4;
        for (int back = kTrail; back >= 0; --back) {
          const double then = std::max(since - back * 0.02, 0.0), gone = 1 - (1 - then) * (1 - then) * (1 - then);
          n_color(faded(back == 0 ? N_Relief::mix(colour, NTK_WHITE, 0.4F) : colour, (1 - since) * (1 - 0.18 * back)));
          disc(left + far * gone * std::cos(angle), top + far * gone * std::sin(angle) + h * 0.16 * then * then, h * 0.0032 * (1 - 0.12 * back));
        }
      }
    }
  }
};

class Tiles : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    constexpr int kRows = 6;
    const double side = static_cast<double>(h) / kRows, gap = side * 0.08;
    const int columns = static_cast<int>(std::ceil(w / side)) + 1;
    const double before = (columns * side - w) / 2;
    for (int row = 0; row < kRows; ++row)
      for (int column = 0; column < columns; ++column) {
        const auto which = static_cast<std::uint64_t>(row * 1000 + column);
        const double turn = t * (0.05 + 0.05 * chance(which, 1)) + chance(which, 2), now = part(turn);
        const double light = std::sin(now * std::numbers::pi), size = (side - gap) * (0.72 + 0.28 * light);
        const auto colour = static_cast<std::size_t>(chance(which, 5 + static_cast<std::uint64_t>(turn)) * kBright.size()) % kBright.size();
        const auto edge = static_cast<int>(std::lround(size));
        n_color(faded(colour_of(kBright[colour]), 0.08 + 0.80 * light * light));
        n_rounded_rectf(static_cast<int>(std::lround(x - before + column * side + (side - size) / 2)), static_cast<int>(std::lround(y + row * side + (side - size) / 2)),
                        edge, edge, std::max(edge / 7, 1));
      }
  }
};

// From edge to edge and back.
double bounce(double way, double room) {
  if (room <= 0) return 0;
  const double at = std::fmod(way, 2 * room);
  return at < room ? at : 2 * room - at;
}

class Logo : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    night(x, y, w, h);
    const int side = std::max(h / 5, 16);
    N_Image *logo = find_icon("org.nexodesktop.NDE", side);
    if (!logo) return;
    const double speed = h * 0.09;
    logo->draw(x + static_cast<int>(bounce(w * 0.37 + t * speed * 1.13, w - side)), y + static_cast<int>(bounce(h * 0.3 + t * speed, h - side)));
  }
};

// It wanders, so that nothing burns into the screen.
class Clock : public Scene {
 public:
  void draw(double t, int x, int y, int w, int h) override {
    n_rectf(x, y, w, h, NTK_BLACK);
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
    if (!localtime_r(&now, &parts)) return;
    std::array<char, 64> time{}, date{};
    // TRANSLATORS: the time of day, for strftime(); "%I:%M %p" where a day has twice twelve hours
    if (std::strftime(time.data(), time.size(), _("%H:%M"), &parts) == 0) return;
    // TRANSLATORS: a day, for strftime(), such as "Monday, 3 May"
    if (std::strftime(date.data(), date.size(), _("%A, %e %B"), &parts) == 0) return;
    std::string day = date.data();
    if (const auto two = day.find("  "); two != std::string::npos) day.erase(two, 1);  // "%e" has two places
    const int large = std::max(h / 5, 8), small = std::max(h / 24, 5);
    n_font(NTK_HELVETICA, small);
    const double below = n_width(day.c_str());
    n_font(NTK_HELVETICA_BOLD, large);
    const double width = std::max(n_width(time.data()), below);
    const double room_x = std::max(w - width, 0.0) / 2, room_y = std::max(h - large - 2.0 * small, 0.0) / 2;
    const auto middle = static_cast<int>(x + w / 2.0 + room_x * 0.8 * std::sin(t / 47));
    const auto top = static_cast<int>(y + room_y + room_y * 0.8 * std::cos(t / 61));
    const int wide = static_cast<int>(width) + 2;
    n_color(N_Relief::mix(NTK_WHITE, wandering(t / 60), 0.25F));
    n_draw(time.data(), middle - wide / 2, top, wide, large, NTK_ALIGN_CENTER);
    n_font(NTK_HELVETICA, small);
    n_color(N_Relief::mix(NTK_BLACK, NTK_WHITE, 0.6F));
    n_draw(day.c_str(), middle - wide / 2, top + large + small / 2, wide, small + small / 2, NTK_ALIGN_CENTER);
  }
  double pause() const override { return 0.2; }
};

class Black : public Scene {
 public:
  void draw(double, int x, int y, int w, int h) override { n_rectf(x, y, w, h, NTK_BLACK); }
  double pause() const override { return 60; }
};

class Pictures : public Scene {
 public:
  explicit Pictures(const std::filesystem::path &folder) : all_(pictures_in(folder.empty() ? pictures_folder() : folder)) {}

  void prepare(double t, int w, int h) override {
    constexpr double kEach = 12;  // seconds
    const auto number = static_cast<long>(t / kEach);
    if (all_.empty() || (number == number_ && w == w_ && h == h_)) return;
    if (number != number_) style_.picture = next_picture(all_, style_.picture, true, static_cast<std::uint32_t>(random_())).string();
    number_ = number;
    w_ = w;
    h_ = h;
    picture_.prepare(style_, w, h);
  }
  void draw(double, int x, int y, int w, int h) override {
    if (!all_.empty()) return picture_.draw(x, y, w, h);
    night(x, y, w, h);
    n_color(faded(NTK_WHITE, 0.7));
    n_font(NTK_HELVETICA, std::clamp(h / 30, 8, 40));
    n_draw(_("There are no pictures in the folder."), x, y, w, h, NTK_ALIGN_CENTER | NTK_ALIGN_WRAP);
  }
  double pause() const override { return 1; }

 private:
  const std::vector<std::filesystem::path> all_;
  std::random_device random_;
  WallpaperStyle style_;
  Wallpaper picture_;
  long number_ = -1;
  int w_ = 0, h_ = 0;
};

}  // namespace

std::unique_ptr<Scene> make_scene(const std::string &id, const std::filesystem::path &pictures) {
  if (id == "bubbles") return std::make_unique<Bubbles>();
  if (id == "stars") return std::make_unique<Stars>();
  if (id == "fireworks") return std::make_unique<Fireworks>();
  if (id == "tiles") return std::make_unique<Tiles>();
  if (id == "logo") return std::make_unique<Logo>();
  if (id == "clock") return std::make_unique<Clock>();
  if (id == "pictures") return std::make_unique<Pictures>(pictures);
  if (id == "black") return std::make_unique<Black>();
  return std::make_unique<Ribbons>();
}

std::string scene_label(const std::string &id) {
  if (id == "ribbons") return _("Ribbons");
  if (id == "bubbles") return _("Bubbles");
  if (id == "stars") return _("Stars");
  if (id == "fireworks") return _("Fireworks");
  if (id == "tiles") return _("Coloured tiles");
  if (id == "logo") return _("Logo");
  if (id == "clock") return _("Clock");
  if (id == "pictures") return _("My pictures");
  if (id == "black") return _("Only black");
  return id;
}

}  // namespace nde
