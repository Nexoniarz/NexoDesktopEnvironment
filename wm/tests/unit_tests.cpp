// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <algorithm>
#include <climits>
#include <cstdio>
#include <sstream>

#include "config.hpp"
#include "geometry.hpp"
#include "shake.hpp"
#include "soft.hpp"

using namespace nexowm;

namespace {

int failures = 0;

#define CHECK(condition)                                                     \
  do {                                                                       \
    if (!(condition)) {                                                      \
      std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);    \
      ++failures;                                                            \
    }                                                                        \
  } while (false)

const Rect kMonitor{0, 0, 1920, 1080};

void test_extents() {
  const Extents e{1, 2, 30, 4};
  const Rect client{100, 100, 200, 150};
  CHECK((grow(client, e) == Rect{99, 70, 203, 184}));
  CHECK(shrink(grow(client, e), e) == client);
  CHECK(shrink({0, 0, 1, 1}, e).w == 1);  // never empty or negative
}

void test_constrain() {
  SizeLimits l;
  l.min = {100, 50};
  l.max = {400, 300};
  CHECK((constrain({10, 10}, sanitize(l)) == Size{100, 50}));
  CHECK((constrain({9999, 9999}, sanitize(l)) == Size{400, 300}));

  SizeLimits terminal;
  terminal.base = {4, 4};
  terminal.min = {14, 24};
  terminal.increment = {10, 20};
  CHECK((constrain({99, 99}, sanitize(terminal)) == Size{94, 84}));

  SizeLimits video;
  video.min_aspect = video.max_aspect = {16, 9};
  CHECK((constrain({1600, 1600}, sanitize(video)) == Size{1600, 900}));
}

void test_hostile_limits() {
  for (const int bad : {INT_MIN, -1, 0, 1, 32767, 32768, INT_MAX}) {
    SizeLimits l;
    l.min = l.max = l.base = l.increment = l.min_aspect = l.max_aspect = {bad, bad};
    const Size s = constrain({bad, bad}, sanitize(l));
    CHECK(s.w >= 1 && s.w <= kMaxCoordinate);
    CHECK(s.h >= 1 && s.h <= kMaxCoordinate);
  }
  SizeLimits thin;
  thin.max_aspect = {1, INT_MAX};
  CHECK(constrain({500, 500}, sanitize(thin)).w >= 1);
}

void test_tiles() {
  const Rect odd{0, 30, 1921, 1051};
  const Rect l = tile_rect(Tile::Left, odd), r = tile_rect(Tile::Right, odd);
  CHECK(l.right() == r.x && r.right() == odd.right());
  const Rect t = tile_rect(Tile::TopLeft, odd), b = tile_rect(Tile::BottomLeft, odd);
  CHECK(t.bottom() == b.y && b.bottom() == odd.bottom());

  CHECK((drop_zone(0, 540, kMonitor, 3) == DropZone{Tile::Left, false}));
  CHECK((drop_zone(1919, 5, kMonitor, 3) == DropZone{Tile::TopRight, false}));
  CHECK((drop_zone(900, 0, kMonitor, 3) == DropZone{Tile::None, true}));
  CHECK((drop_zone(900, 1079, kMonitor, 3) == DropZone{}));
  CHECK((drop_zone(3, 540, kMonitor, 3) == DropZone{}));  // just outside the edge
}

void test_snap() {
  CHECK((snap_move({8, 300, 100, 100}, kMonitor, {}, 10) == Rect{0, 300, 100, 100}));
  CHECK((snap_move({11, 300, 100, 100}, kMonitor, {}, 10) == Rect{11, 300, 100, 100}));
  const Rect other{500, 300, 200, 200};
  CHECK((snap_move({395, 350, 100, 100}, kMonitor, {other}, 10) == Rect{400, 350, 100, 100}));
  CHECK((snap_move({395, 700, 100, 100}, kMonitor, {other}, 10) == Rect{395, 700, 100, 100}));
}

void test_workarea() {
  const Size screen{3840, 1080};
  const Rect left{0, 0, 1920, 1080}, right{1920, 0, 1920, 1080};
  Strut panel;
  panel.top = 40;
  panel.top_start = 0;
  panel.top_end = 1919;
  CHECK((workarea(left, screen, {panel}) == Rect{0, 40, 1920, 1040}));
  CHECK(workarea(right, screen, {panel}) == right);

  Strut greedy;
  greedy.left = greedy.right = greedy.top = greedy.bottom = kMaxCoordinate;
  CHECK(workarea(left, screen, {greedy}) == left);
}

void test_monitors_and_placing() {
  const std::vector<Rect> monitors{{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}};
  CHECK(monitor_for({1900, 0, 500, 500}, monitors) == 1);
  CHECK(monitor_for({-5000, 0, 10, 10}, monitors) == 0);
  CHECK(monitor_for({9000, 0, 10, 10}, monitors) == 1);

  const Rect first = place({800, 600}, kMonitor, {});
  CHECK((first == Rect{560, 240, 800, 600}));
  const Rect left_half{0, 0, 960, 1080};
  CHECK(overlap_area(place({800, 600}, kMonitor, {left_half}), left_half) == 0);
  CHECK((place({5000, 5000}, kMonitor, {}) == kMonitor));
}

void test_config() {
  std::istringstream good("[general]\ntheme = light\n accent=blue\nworkspaces = 6\n"
                          "[keys]\nSuper+Return = exec:foo \"a b\"\nAlt+F4 = none\n");
  const ConfigResult r = parse_config(good);
  CHECK(r.warnings.empty());
  CHECK(r.config.theme == ThemeName::Light && r.config.accent == Accent::Blue);
  CHECK(r.config.workspaces == 6);
  CHECK(r.config.keys.at("Alt+F4") == "none");
  CHECK(r.config.keys.contains("Alt+Tab"));  // defaults stay

  std::istringstream bad("stray\n[general]\ntheme = pink\nworkspaces = 0\nworkspaces = 99999999999\n"
                         "nonsense = 1\n[keys]\nSuper+X = explode\nSuper+Y = workspace-99\n[what\n");
  const ConfigResult b = parse_config(bad);
  CHECK(b.warnings.size() == 8);
  CHECK(b.config.workspaces == 4 && b.config.theme == ThemeName::Oled);
}

// How many shakes there are when the pointer goes through these places.
int shakes(const std::vector<std::pair<int, int>> &places, std::uint32_t step, std::uint32_t start = 0) {
  Shake shake(4, 40);
  int count = 0;
  std::uint32_t time = start;
  for (const auto &[x, y] : places) {
    count += shake.moved(x, y, time);
    time += step;
  }
  return count;
}

void test_shake() {
  std::vector<std::pair<int, int>> across, along, tremble, one_way;
  for (int i = 0; i < 24; ++i) {
    const int swing = i % 4 < 2 ? (i % 4) * 60 : (4 - i % 4) * 60;  // 0 60 120 60, as a mouse reports it
    across.emplace_back(500 + swing, 300 + i);
    along.emplace_back(500, 300 + swing);
    tremble.emplace_back(500 + swing / 6, 300);
    one_way.emplace_back(500 + 60 * i, 300);
  }
  CHECK(shakes(across, 40) == 1);  // and not again while the hand goes on
  CHECK(shakes(along, 40) == 1);
  CHECK(shakes(across, 40, UINT32_MAX - 300) == 1);  // the server's time starts again from 0
  CHECK(shakes(across, 400) == 0);  // slowly there and back
  CHECK(shakes(tremble, 40) == 0);
  CHECK(shakes(one_way, 40) == 0);
  // After a rest it counts again.
  Shake shake(4, 40);
  int count = 0;
  for (const std::uint32_t start : {0U, 2000U, 4000U})
    for (std::size_t i = 0; i < across.size(); ++i)
      count += shake.moved(across[i].first, across[i].second, start + 30 * static_cast<std::uint32_t>(i));
  CHECK(count == 3);
}

void test_split_command() {
  CHECK((split_command("  a  'b c' \"d \\\" e\" f\\ g ''") ==
         std::vector<std::string>{"a", "b c", "d \" e", "f g", ""}));
  CHECK(split_command("a 'unfinished").empty());
  CHECK(!is_known_action("exec:") && !is_known_action("exec:   "));
}

void test_setting_without_section() {
  std::istringstream in("theme = light\n[broken\ntheme = light\n");
  const ConfigResult result = parse_config(in);
  CHECK(result.warnings.size() == 2);  // the first line, and the broken header
  CHECK(result.config.theme == Config{}.theme);
}

void test_theme() {
  Config c;
  apply_theme(c, "light blue");
  CHECK(c.theme == ThemeName::Light && c.accent == Accent::Blue);
  apply_theme(c, "  nonsense dark ");
  CHECK(c.theme == ThemeName::Dark && c.accent == Accent::Blue);
  apply_theme(c, "");
  CHECK(c.theme == ThemeName::Dark);
  CHECK(c.colors.empty());
  apply_theme(c, "light mono square plane=102030 text=GG0000 text=12345 line=1234567 other=000000");
  CHECK(c.theme == ThemeName::Light && c.colors.size() == 2);  // and one that no part has
  CHECK(c.colors.at("plane") == 0xFF102030U);
  CHECK(c.window_radius == 4 && c.key_radius == 3 && c.key_drawing == KeyDrawing::Relief);
  apply_theme(c, "window-radius=0 key-radius=9 key-drawing=bevel");
  CHECK(c.window_radius == 0 && c.key_radius == 9 && c.key_drawing == KeyDrawing::Bevel);
  apply_theme(c, "window-radius=-1 key-radius=99999 key-drawing=other window-radius=");
  CHECK(c.window_radius == 0 && c.key_radius == 9 && c.key_drawing == KeyDrawing::Bevel);
  const std::string font = c.font;
  apply_theme(c, "font=");
  CHECK(c.font == font);
  apply_theme(c, "font=Segoe+UI,Selawik");
  CHECK(c.font == "Segoe UI,Selawik");
  apply_theme(c, "soft key-drawing=flat");
  CHECK(c.window_radius == 8 && c.key_drawing == KeyDrawing::Flat);
}

void test_soft_edges() {
  for (const int radius : {0, 1, 12, 64}) {
    const std::vector<std::uint8_t> corner = corner_coverage(radius);
    CHECK(corner.size() == static_cast<std::size_t>(radius) * static_cast<std::size_t>(radius));
    if (radius < 2) continue;
    CHECK(corner.front() == 0 && corner.back() == 255);
    CHECK(std::ranges::any_of(corner, [](int v) { return v > 0 && v < 255; }));  // smooth
    const std::vector<std::uint8_t> line = corner_line(radius, 1);
    CHECK(line.size() == corner.size() && line.front() == 0 && line.back() == 0);
    // It meets the straight lines at both ends.
    CHECK(line[static_cast<std::size_t>(radius) - 1] > 200 && line[corner.size() - static_cast<std::size_t>(radius)] > 200);
  }
  for (const int level : {-5, 1, 2, 3, 99}) {
    const ShadowKind &kind = shadow_kind(level);
    const std::vector<double> edge = shadow_profile(kind);
    CHECK(edge.size() == 2 * static_cast<std::size_t>(shadow_reach(kind)));
    CHECK(edge.front() == 0 && edge.back() > 0.99 && edge.back() <= 1);
    CHECK(std::ranges::is_sorted(edge));
  }
}

}  // namespace

int main() {
  test_setting_without_section();
  test_theme();
  test_soft_edges();
  test_extents();
  test_constrain();
  test_hostile_limits();
  test_tiles();
  test_snap();
  test_workarea();
  test_monitors_and_placing();
  test_config();
  test_split_command();
  test_shake();
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
