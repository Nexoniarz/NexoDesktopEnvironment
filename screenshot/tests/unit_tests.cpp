// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "drawing.hpp"
#include "effects.hpp"
#include "selection.hpp"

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
                          Shape::Kind::Text, Shape::Kind::Number, Shape::Kind::Pixels, Shape::Kind::Blur}) {
    d.add({kind, kRed, 0, {}});
    d.add({kind, kRed, 1000, {{0, 0}}});
    d.add({kind, kRed, 2, {{-huge, -huge}, {huge, huge}}});
    d.add({kind, kRed, 2, {{1, 1}, {1, 1}}});
  }
  CHECK(d.picture().rgb.size() == 18);
  d.turn();
  d.mirror(true);
  d.resize(7, 1);
  CHECK(d.picture().rgb.size() == 21);
  for (const int nothing : {0, -1}) d.resize(nothing, 5);
  CHECK(d.picture().w == 7);
}

void test_shapes_follow_the_picture() {
  Drawing d(plain(40, 30));
  d.add({Shape::Kind::Box, kRed, 2, {{10, 5}, {20, 15}}, {}, {}, true});
  CHECK(at(d.picture(), 15, 10) == kRed && hits(d.shapes()[0], {15, 10}, 0));
  const auto mask = std::make_shared<Mask>(Mask{2, 1, {255, 0}});
  d.add({Shape::Kind::Text, 0x00FF00, 2, {{30, 20}}, mask, "a"});
  d.turn();
  CHECK(d.picture().w == 30 && at(d.picture(), 30 - 10, 15) == kRed);
  CHECK(at(d.picture(), 9, 30) == 0x00FF00 && at(d.picture(), 9, 31) == 0 && d.shapes()[1].text.empty());
  d.turn(3);
  CHECK(d.picture().w == 40 && at(d.picture(), 15, 10) == kRed && at(d.picture(), 30, 20) == 0x00FF00 && at(d.picture(), 31, 20) == 0);
  d.mirror(true);
  CHECK(at(d.picture(), 25, 10) == kRed && at(d.picture(), 8, 20) == 0x00FF00);  // the letters as before
  d.mirror(false);
  CHECK(at(d.picture(), 25, 20) == kRed && at(d.picture(), 8, 9) == 0x00FF00);
  d.undo();
  d.undo();
  d.resize(80, 60);
  CHECK(d.picture().w == 80 && at(d.picture(), 30, 20) == kRed && at(d.picture(), 50, 20) == 0);
  d.undo();
  d.crop({12, 0, 10, 30});
  CHECK(d.shapes().size() == 1 && at(d.picture(), 3, 10) == kRed);
  d.remove(0);
  CHECK(at(d.picture(), 3, 10) == 0);  // it was still a shape
}

void test_grips() {
  Shape box{Shape::Kind::Box, kRed, 2, {{10, 10}, {20, 20}}};
  CHECK(grips(box).size() == 4);
  pull(box, 1, {30, 5});
  CHECK(box.points[0].x == 10 && box.points[0].y == 5 && box.points[1].x == 30 && box.points[1].y == 20);
  pull(box, 3, {0, 40});
  CHECK(box.points[0].x == 0 && box.points[0].y == 5 && box.points[1].y == 40);
  Shape line{Shape::Kind::Arrow, kRed, 2, {{1, 1}, {2, 2}}};
  pull(line, 1, {9, 9});
  pull(line, 2, {5, 5});
  CHECK(line.points[0].x == 1 && line.points[1].x == 9);
  CHECK(nde::grips({Shape::Kind::Text, kRed, 2, {{1, 1}}}).empty());
}

void test_effects() {
  using nde::Adjustment, nde::Effect;
  Shot shot = plain(4, 1, 100);
  shot.rgb[0] = 200;
  Shot one = shot;
  apply(one, {0, 0, 1, 1}, Effect::Grey);
  CHECK(one.rgb[0] == one.rgb[1] && one.rgb[1] == one.rgb[2] && one.rgb[0] == 130);
  one = shot;
  apply(one, {1, 0, 1, 1}, Effect::Invert);
  CHECK(at(one, 1, 0) == 0x9B9B9B && at(one, 0, 0) == at(shot, 0, 0) && at(one, 2, 0) == 0x646464);
  for (const Effect effect : nde::kEffects) {  // also of nothing
    one = shot;
    apply(one, {9, 9, 5, 5}, effect);
    CHECK(one.rgb == shot.rgb);
    Shot none;
    apply(none, {0, 0, 5, 5}, effect);
  }
  one = plain(5, 5, 90);
  apply(one, one.area(), Effect::Sharpen);
  blur(one, one.area(), 3);
  CHECK(at(one, 2, 2) == 0x5A5A5A);  // what is even stays so
  one = shot;
  adjust(one, one.area(), {});
  CHECK(one.rgb == shot.rgb);
  adjust(one, one.area(), Adjustment{.brightness = 100});
  CHECK(one.rgb[3] > 220);
  one = shot;
  adjust(one, one.area(), Adjustment{.saturation = -100});
  CHECK(one.rgb[0] == one.rgb[1]);
  // Of half black and half white, a quarter of the size is grey, and no pixel is lost.
  Shot halves = plain(8, 8);
  for (std::size_t i = 0; i < halves.rgb.size(); ++i) halves.rgb[i] = i / 3 % 2 ? 255 : 0;
  const Shot small = resized(halves, 2, 2);
  CHECK(small.w == 2 && small.rgb.size() == 12 && small.rgb[0] > 100 && small.rgb[0] < 155);
  CHECK(resized(shot, 4, 1).rgb == shot.rgb && resized(shot, 0, 1).rgb.empty() && resized(Shot{}, 3, 3).rgb.empty());
}

void test_trying() {
  Drawing d(plain(4, 4));
  d.add({Shape::Kind::Line, kRed, 1, {{0, 0.5}, {3, 0.5}}});
  const auto state = d.state();
  d.try_base(plain(4, 4, 50));
  CHECK(at(d.picture(), 2, 3) == 0x323232 && at(d.picture(), 1, 0) == kRed && d.state() == state);
  d.try_base(std::nullopt);
  CHECK(at(d.picture(), 2, 3) == 0);
  d.change_base(plain(4, 4, 50));
  CHECK(at(d.picture(), 2, 3) == 0x323232 && d.state() != state);
  d.undo();
  CHECK(at(d.picture(), 2, 3) == 0 && d.state() == state);
}

}  // namespace

namespace {

void test_selection() {
  nde::Selection s(200, 100);
  const auto draw = [&s](int x, int y, int to_x, int to_y) {
    s.begin(x, y);
    s.drag(to_x, to_y);
    return s.end();
  };
  CHECK(!draw(10, 10, 11, 11) && s.area().empty());        // a click
  CHECK(draw(60, 50, 20, 10) && s.area() == Area(20, 10, 40, 40));
  CHECK(draw(40, 30, 50, 35) && s.area() == Area(30, 15, 40, 40));  // moved
  CHECK(draw(50, 35, 500, 500) && s.area() == Area(160, 60, 40, 40));  // no further than the screen
  CHECK(draw(160, 80, 140, 80) && s.area() == Area(140, 60, 60, 40));  // the left edge
  CHECK(draw(200, 100, 190, 90) && s.area() == Area(140, 60, 50, 30));  // the corner
  CHECK(draw(140, 75, 199, 75) && s.area() == Area(190, 60, 9, 30));  // over the other edge
  CHECK(!draw(195, 62, 195, 62) && s.area() == Area(190, 60, 9, 30));
  CHECK(draw(10, 10, 50, 50) && s.area() == Area(10, 10, 40, 40));  // beside it: a new one
  s.move(-50, 1);
  s.grow(1000, -1000);
  CHECK(s.area() == Area(0, 11, 200, nde::Selection::kLeast));
  CHECK(s.grip_at(100, 90).none());
}

}  // namespace

int main() {
  test_selection();
  test_lines();
  test_marker_covers_once();
  test_pixels_hide();
  test_letters();
  test_steps();
  test_extremes();
  test_shapes_follow_the_picture();
  test_grips();
  test_effects();
  test_trying();
  if (failures == 0) std::puts("all good");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
