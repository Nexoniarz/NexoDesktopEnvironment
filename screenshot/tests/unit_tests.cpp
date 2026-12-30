// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "drawing.hpp"

namespace {

using nde::Area, nde::Drawing, nde::Mask, nde::Shape, nde::Shot;

int failures = 0;

#define CHECK(what)                                                            \
  do {                                                                         \
    if (!(what)) {                                                             \
      std::fprintf(stderr, "%s:%d: not true: %s\n", __FILE__, __LINE__, #what); \
      ++failures;                                                              \
    }                                                                          \
  } while (false)

constexpr std::uint32_t kRed = 0xFF0000;

Shot plain(int w, int h, unsigned char value = 0) {
  return {w, h, std::vector<unsigned char>(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3, value)};
}

std::uint32_t at(const Shot &shot, int x, int y) {
  const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.w) + static_cast<std::size_t>(x)) * 3;
  return static_cast<std::uint32_t>(shot.rgb[i] << 16 | shot.rgb[i + 1] << 8 | shot.rgb[i + 2]);
}

void test_lines() {
  Drawing d(plain(40, 30));
  d.add({Shape::Kind::Line, kRed, 4, {{5, 10}, {30, 10}}});
  CHECK(at(d.picture(), 15, 9) == kRed && at(d.picture(), 15, 10) == kRed && at(d.picture(), 15, 14) == 0 && at(d.picture(), 35, 10) == 0);
  d.add({Shape::Kind::Box, 0x00FF00, 2, {{20, 25}, {10, 15}}});
  CHECK(at(d.picture(), 10, 20) == 0x00FF00 && at(d.picture(), 15, 20) == 0 && at(d.picture(), 15, 15) == 0x00FF00);
  d.add({Shape::Kind::Ellipse, 0x0000FF, 4, {{22, 16}, {38, 28}}});
  CHECK(at(d.picture(), 30, 22) == 0 && at(d.picture(), 22, 22) == 0x0000FF && at(d.picture(), 38, 16) == 0);
  d.add({Shape::Kind::Arrow, 0xFFFFFF, 2, {{2, 2}, {30, 2}}});
  CHECK(at(d.picture(), 10, 2) == 0xFFFFFF && at(d.picture(), 24, 4) != 0 && at(d.picture(), 10, 5) == 0);
}

void test_marker_covers_once() {
  Drawing d(plain(40, 30, 100));
  d.add({Shape::Kind::Marker, kRed, 2, {{5, 10}, {30, 10}, {5, 10}}});
  const std::uint32_t once = at(d.picture(), 15, 10);
  CHECK(once != 0x646464 && once != kRed);
  Drawing e(plain(40, 30, 100));
  e.add({Shape::Kind::Marker, kRed, 2, {{5, 10}, {30, 10}}});
  CHECK(at(e.picture(), 15, 10) == once);
}

void test_pixels_hide() {
  Shot shot = plain(40, 40);
  for (std::size_t i = 0; i < shot.rgb.size(); i += 6) shot.rgb[i] = shot.rgb[i + 1] = shot.rgb[i + 2] = 200;
  Drawing d(shot);
  d.add({Shape::Kind::Pixels, 0, 4, {{10, 10}, {30, 30}}});
  CHECK(at(d.picture(), 12, 12) == at(d.picture(), 13, 12) && at(d.picture(), 5, 5) != at(d.picture(), 6, 5));
  CHECK(at(d.picture(), 31, 12) == at(Drawing(shot).picture(), 31, 12));
}

void test_letters() {
  Drawing d(plain(20, 20));
  const auto mask = std::make_shared<Mask>(Mask{2, 1, {255, 0}});
  d.add({Shape::Kind::Text, kRed, 4, {{19, 5}}, mask});  // half of it is outside
  CHECK(at(d.picture(), 19, 5) == kRed);
  d.add({Shape::Kind::Number, 0xFFFFFF, 4, {{8, 8}}, mask});
  CHECK(at(d.picture(), 7, 8) == 0 && at(d.picture(), 10, 8) == 0xFFFFFF);
}

void test_steps() {
  Drawing d(plain(40, 30));
  const std::uint64_t first = d.state();
  const Shape line{Shape::Kind::Line, kRed, 4, {{5, 10}, {30, 10}}};
  CHECK(!d.can_undo());
  d.add(line);
  CHECK(hits(d.shapes()[0], {15, 13}, 2) && !hits(d.shapes()[0], {15, 20}, 2));
  // While it is moved it isn't where it was, nor where it has just been.
  d.lift(0);
  CHECK(at(d.picture(), 15, 10) == 0);
  Shape moved = line;
  for (const double y : {18.0, 24.0}) {
    for (nde::Point &p : moved.points) p.y = y;
    d.preview(&moved);
  }
  CHECK(at(d.picture(), 15, 24) == kRed && at(d.picture(), 15, 18) == 0);
  d.replace(0, moved);
  CHECK(at(d.picture(), 15, 24) == kRed && d.shapes().size() == 1);
  d.undo();
  CHECK(at(d.picture(), 15, 10) == kRed && at(d.picture(), 15, 24) == 0);
  d.crop({10, 5, 20, 10});
  CHECK(d.picture().w == 20 && d.picture().h == 10 && at(d.picture(), 5, 5) == kRed && !d.can_redo());
  d.turn();
  CHECK(d.picture().w == 10 && d.picture().h == 20 && at(d.picture(), 4, 5) == kRed && at(d.picture(), 9, 5) == 0);
  for (int i = 0; i < 3; ++i) d.undo();
  CHECK(d.state() == first && d.picture().w == 40 && at(d.picture(), 15, 10) == 0 && !d.can_undo());
  for (int i = 0; i < 4; ++i) d.redo();
  CHECK(d.picture().w == 10 && !d.can_redo());
  d.crop({100, 100, 5, 5});
  CHECK(d.picture().w == 10);
  for (int i = 0; i < 300; ++i) d.add(line);
  while (d.can_undo()) d.undo();
  CHECK(!d.shapes().empty());  // the oldest steps are forgotten
}

void test_extremes() {
  const double huge = std::numeric_limits<double>::max();
  Drawing d(plain(3, 2));
  for (const auto kind : {Shape::Kind::Pen, Shape::Kind::Marker, Shape::Kind::Line, Shape::Kind::Arrow, Shape::Kind::Box, Shape::Kind::Ellipse,
                          Shape::Kind::Text, Shape::Kind::Number, Shape::Kind::Pixels}) {
    d.add({kind, kRed, 0, {}});
    d.add({kind, kRed, 1000, {{0, 0}}});
    d.add({kind, kRed, 2, {{-huge, -huge}, {huge, huge}}});
    d.add({kind, kRed, 2, {{1, 1}, {1, 1}}});
  }
  CHECK(d.picture().rgb.size() == 18);
}

}  // namespace

int main() {
  test_lines();
  test_marker_covers_once();
  test_pixels_hide();
  test_letters();
  test_steps();
  test_extremes();
  if (failures == 0) std::puts("all good");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
