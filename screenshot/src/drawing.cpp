// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "drawing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace nde {

namespace {

constexpr double kMarkerWidth = 4, kMarkerStrength = 0.45;  // times the width of a pen; and how much it hides
constexpr int kLeastBlock = 10;                             // pixels: smaller ones could still be read
constexpr double kFarthest = 100000;                        // no screen is that large, and int is far away

struct Segment {
  Point a, b;
};

double distance(Point p, const Segment &s) {
  const double dx = s.b.x - s.a.x, dy = s.b.y - s.a.y, length = dx * dx + dy * dy;
  const double along = length > 0 ? std::clamp(((p.x - s.a.x) * dx + (p.y - s.a.y) * dy) / length, 0.0, 1.0) : 0;
  return std::hypot(p.x - s.a.x - along * dx, p.y - s.a.y - along * dy);
}

Point kept(Point p) { return {std::clamp(p.x, -kFarthest, kFarthest), std::clamp(p.y, -kFarthest, kFarthest)}; }

// Everything that is made of lines, as lines.
std::vector<Segment> segments(const Shape &shape) {
  std::vector<Segment> out;
  if (shape.points.empty()) return out;
  const Point a = kept(shape.points.front()), b = kept(shape.points.back());
  switch (shape.kind) {
    case Shape::Kind::Pen:
    case Shape::Kind::Marker:
      if (shape.points.size() == 1) out.push_back({a, a});
      for (std::size_t i = 1; i < shape.points.size(); ++i) out.push_back({kept(shape.points[i - 1]), kept(shape.points[i])});
      break;
    case Shape::Kind::Arrow: {
      constexpr double kHead = 5, kSpread = 0.45;  // times the width; and radians to each side
      const double length = std::hypot(b.x - a.x, b.y - a.y), angle = std::atan2(b.y - a.y, b.x - a.x);
      const double head = std::min(shape.width * kHead + 4, length);
      for (const double side : {angle - kSpread, angle + kSpread})
        out.push_back({b, {b.x - head * std::cos(side), b.y - head * std::sin(side)}});
      out.push_back({a, b});
      break;
    }
    case Shape::Kind::Line: out.push_back({a, b}); break;
    case Shape::Kind::Box: out = {{a, {b.x, a.y}}, {{b.x, a.y}, b}, {b, {a.x, b.y}}, {{a.x, b.y}, a}}; break;
    case Shape::Kind::Ellipse: {
      const double wide = std::abs(b.x - a.x) / 2, high = std::abs(b.y - a.y) / 2;
      const int parts = std::clamp(static_cast<int>(wide + high), 24, 240);
      const auto at = [&](int i) {
        const double angle = 2 * std::numbers::pi * i / parts;
        return Point{(a.x + b.x) / 2 + wide * std::cos(angle), (a.y + b.y) / 2 + high * std::sin(angle)};
      };
      for (int i = 0; i < parts; ++i) out.push_back({at(i), at(i + 1)});
      break;
    }
    default: break;
  }
  return out;
}

double radius(const Shape &shape) { return std::max(shape.width, 1.0) / 2 * (shape.kind == Shape::Kind::Marker ? kMarkerWidth : 1); }

Area around(double left, double top, double right, double bottom) {
  const int x = static_cast<int>(std::floor(left)), y = static_cast<int>(std::floor(top));
  return {x, y, static_cast<int>(std::ceil(right)) - x + 1, static_cast<int>(std::ceil(bottom)) - y + 1};
}

Area around(const Segment &s, double reach) {
  return around(std::min(s.a.x, s.b.x) - reach, std::min(s.a.y, s.b.y) - reach, std::max(s.a.x, s.b.x) + reach, std::max(s.a.y, s.b.y) + reach);
}

double disc(const Shape &shape) {  // the radius of a number's
  const double letters = shape.letters ? std::hypot(shape.letters->w, shape.letters->h) / 2 : 0;
  return std::max(letters, radius(shape)) + 2;
}

std::array<double, 3> parts(std::uint32_t rgb) {
  return {static_cast<double>(rgb >> 16 & 0xFF), static_cast<double>(rgb >> 8 & 0xFF), static_cast<double>(rgb & 0xFF)};
}

unsigned char *pixel(Shot &shot, int x, int y) {
  return shot.rgb.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.w) + static_cast<std::size_t>(x)) * 3;
}

void blend(unsigned char *to, const std::array<double, 3> &colour, double cover) {
  for (std::size_t i = 0; i < colour.size(); ++i) to[i] = static_cast<unsigned char>(std::lround(to[i] + (colour[i] - to[i]) * cover));
}

// Each pixel is covered once, however often the lines cross.
void paint_lines(const Shape &shape, Shot &onto, const Area &area) {
  std::vector<unsigned char> cover(static_cast<std::size_t>(area.w) * static_cast<std::size_t>(area.h));
  constexpr double kFull = 255, kMiddle = 0.5;
  const double reach = radius(shape);
  const auto at = [&area](int x, int y) {
    return static_cast<std::size_t>(y - area.y) * static_cast<std::size_t>(area.w) + static_cast<std::size_t>(x - area.x);
  };
  for (const Segment &s : segments(shape)) {
    const Area part = common(around(s, reach + 1), area);
    for (int y = part.y; y < part.y + part.h; ++y)
      for (int x = part.x; x < part.x + part.w; ++x) {
        const double now = std::clamp(reach + kMiddle - distance({x + kMiddle, y + kMiddle}, s), 0.0, 1.0);
        unsigned char &kept_cover = cover[at(x, y)];
        kept_cover = std::max(kept_cover, static_cast<unsigned char>(std::lround(now * kFull)));
      }
  }
  const auto colour = parts(shape.rgb);
  const double strength = (shape.kind == Shape::Kind::Marker ? kMarkerStrength : 1) / kFull;
  for (int y = area.y; y < area.y + area.h; ++y)
    for (int x = area.x; x < area.x + area.w; ++x)
      if (const unsigned char covered = cover[at(x, y)]) blend(pixel(onto, x, y), colour, covered * strength);
}

void paint_letters(const Mask &mask, int left, int top, const std::array<double, 3> &colour, Shot &onto, const Area &area) {
  const Area part = common({left, top, mask.w, mask.h}, area);
  constexpr double kFull = 255;
  for (int y = part.y; y < part.y + part.h; ++y)
    for (int x = part.x; x < part.x + part.w; ++x) {
      const std::size_t at = static_cast<std::size_t>(y - top) * static_cast<std::size_t>(mask.w) + static_cast<std::size_t>(x - left);
      if (mask.cover[at]) blend(pixel(onto, x, y), colour, mask.cover[at] / kFull);
    }
}

void paint_number(const Shape &shape, Shot &onto, const Area &area) {
  const Point middle = kept(shape.points[0]);
  const auto colour = parts(shape.rgb);
  const double reach = disc(shape);
  for (int y = area.y; y < area.y + area.h; ++y)
    for (int x = area.x; x < area.x + area.w; ++x) {
      const double cover = std::clamp(reach + 0.5 - std::hypot(x + 0.5 - middle.x, y + 0.5 - middle.y), 0.0, 1.0);
      if (cover > 0) blend(pixel(onto, x, y), colour, cover);
    }
  if (!shape.letters) return;
  constexpr double kRed = 0.299, kGreen = 0.587, kBlue = 0.114, kBright = 160;  // how bright people see them
  const double bright = colour[0] * kRed + colour[1] * kGreen + colour[2] * kBlue;
  paint_letters(*shape.letters, static_cast<int>(std::lround(middle.x - shape.letters->w / 2.0)),
                static_cast<int>(std::lround(middle.y - shape.letters->h / 2.0)), parts(bright > kBright ? 0x000000 : 0xFFFFFF), onto, area);
}

// Makes it unreadable: large blocks of the average colour. They don't depend on `only`.
void paint_pixels(const Shape &shape, Shot &onto) {
  const Area area = common(bounds(shape), onto.area());
  const int block = std::max(kLeastBlock, std::min(area.w, area.h) / 8);
  for (int top = area.y; top < area.y + area.h; top += block)
    for (int left = area.x; left < area.x + area.w; left += block) {
      const Area part = common({left, top, block, block}, area);
      std::array<std::uint64_t, 3> sum{};
      for (int y = part.y; y < part.y + part.h; ++y)
        for (int x = part.x; x < part.x + part.w; ++x)
          for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += pixel(onto, x, y)[i];
      const auto count = static_cast<std::uint64_t>(part.w) * static_cast<std::uint64_t>(part.h);
      for (int y = part.y; y < part.y + part.h; ++y)
        for (int x = part.x; x < part.x + part.w; ++x)
          for (std::size_t i = 0; i < sum.size(); ++i) pixel(onto, x, y)[i] = static_cast<unsigned char>(sum[i] / count);
    }
}

}  // namespace

Area bounds(const Shape &shape) {
  if (shape.points.empty()) return {};
  const Point a = kept(shape.points.front()), b = kept(shape.points.back());
  if (shape.kind == Shape::Kind::Text) {
    if (!shape.letters) return {};
    return {static_cast<int>(std::lround(a.x)), static_cast<int>(std::lround(a.y)), shape.letters->w, shape.letters->h};
  }
  if (shape.kind == Shape::Kind::Number) return around({a, a}, disc(shape) + 1);
  if (shape.kind == Shape::Kind::Pixels) {
    const int x = static_cast<int>(std::floor(std::min(a.x, b.x))), y = static_cast<int>(std::floor(std::min(a.y, b.y)));
    return {x, y, static_cast<int>(std::ceil(std::max(a.x, b.x))) - x, static_cast<int>(std::ceil(std::max(a.y, b.y))) - y};
  }
  Area out;
  for (const Segment &s : segments(shape)) out = together(out, around(s, radius(shape) + 1));
  return out;
}

bool hits(const Shape &shape, Point at, double reach) {
  if (shape.kind == Shape::Kind::Text || shape.kind == Shape::Kind::Number || shape.kind == Shape::Kind::Pixels) {
    const Area b = bounds(shape);
    return at.x >= b.x && at.y >= b.y && at.x < b.x + b.w && at.y < b.y + b.h;
  }
  return std::ranges::any_of(segments(shape), [&](const Segment &s) { return distance(at, s) <= radius(shape) + reach; });
}

void paint(const Shape &shape, Shot &onto, const Area &only) {
  const Area area = common(common(bounds(shape), only), onto.area());
  if (area.empty()) return;
  switch (shape.kind) {
    case Shape::Kind::Text:
      return paint_letters(*shape.letters, bounds(shape).x, bounds(shape).y, parts(shape.rgb), onto, area);
    case Shape::Kind::Number: return paint_number(shape, onto, area);
    case Shape::Kind::Pixels: return paint_pixels(shape, onto);
    default: return paint_lines(shape, onto, area);
  }
}

// --- the drawing -------------------------------------------------------------------

Drawing::Drawing(Shot shot) {
  now_.base = std::make_shared<const Shot>(std::move(shot));
  rebuild();
}

void Drawing::rebuild() {
  done_ = *now_.base;
  for (std::size_t i = 0; i < now_.shapes.size(); ++i)
    if (static_cast<int>(i) != lifted_) paint(now_.shapes[i], done_, done_.area());
  shown_ = done_;
  drawn_ = {};
}

Area Drawing::preview(const Shape *shape) {
  const Area before = drawn_;
  for (int y = before.y; y < before.y + before.h; ++y) {
    const unsigned char *from = pixel(done_, before.x, y);
    std::copy_n(from, static_cast<std::size_t>(before.w) * 3, pixel(shown_, before.x, y));
  }
  drawn_ = shape ? common(bounds(*shape), shown_.area()) : Area{};
  if (shape) paint(*shape, shown_, shown_.area());
  if (drawn_.empty()) drawn_ = {};
  return together(before, drawn_);
}

void Drawing::lift(int index) {
  if (index == lifted_) return;
  lifted_ = index;
  rebuild();
}

void Drawing::step(State next) {
  constexpr std::size_t kMostSteps = 100, kMostBases = 6;  // each of these has a picture of its own, which are large
  next.number = ++last_number_;
  undo_.push_back(std::exchange(now_, std::move(next)));
  redo_.clear();
  std::size_t bases = 0;
  for (std::size_t i = undo_.size(); i-- > 0;) {
    if (i + 1 == undo_.size() || undo_[i].base != undo_[i + 1].base) ++bases;
    if (bases <= kMostBases && undo_.size() - i <= kMostSteps) continue;
    undo_.erase(undo_.begin(), undo_.begin() + static_cast<std::ptrdiff_t>(i) + 1);
    break;
  }
  lifted_ = -1;
  rebuild();
}

void Drawing::add(Shape shape) {
  State next = now_;
  next.shapes.push_back(std::move(shape));
  step(std::move(next));
}

void Drawing::replace(std::size_t index, Shape shape) {
  if (index >= now_.shapes.size()) return;
  State next = now_;
  next.shapes[index] = std::move(shape);
  step(std::move(next));
}

void Drawing::remove(std::size_t index) {
  if (index >= now_.shapes.size()) return;
  State next = now_;
  next.shapes.erase(next.shapes.begin() + static_cast<std::ptrdiff_t>(index));
  step(std::move(next));
}

// What is drawn stays drawn, but can no longer be moved.
void Drawing::crop(const Area &area) {
  const Area part = common(area, done_.area());
  if (part.empty() || (part.w == done_.w && part.h == done_.h)) return;
  lift(-1);
  step({std::make_shared<const Shot>(cut(done_, part)), {}, 0});
}

void Drawing::turn() {
  lift(-1);
  Shot out{done_.h, done_.w, std::vector<unsigned char>(done_.rgb.size())};
  for (int y = 0; y < done_.h; ++y)
    for (int x = 0; x < done_.w; ++x) std::copy_n(pixel(done_, x, y), 3, pixel(out, done_.h - 1 - y, x));
  step({std::make_shared<const Shot>(std::move(out)), {}, 0});
}

void Drawing::undo() {
  if (undo_.empty()) return;
  redo_.push_back(std::exchange(now_, std::move(undo_.back())));
  undo_.pop_back();
  lifted_ = -1;
  rebuild();
}

void Drawing::redo() {
  if (redo_.empty()) return;
  undo_.push_back(std::exchange(now_, std::move(redo_.back())));
  redo_.pop_back();
  lifted_ = -1;
  rebuild();
}

}  // namespace nde
