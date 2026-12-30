// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "pictures.hpp"
#include "view.hpp"

using namespace nexo;
using Bytes = std::vector<unsigned char>;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

Bytes jpeg_with(unsigned char orientation, bool big) {
  Bytes b{0xFF, 0xD8, 0xFF, 0xE0, 0, 4, 1, 2, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0};
  if (big) b.insert(b.end(), {'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, orientation, 0, 0});
  else b.insert(b.end(), {'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, orientation, 0, 0, 0});
  b.insert(b.end(), {0, 0, 0, 0, 0xFF, 0xDA});
  return b;
}

void test_camera() {
  for (const bool big : {false, true}) {
    CHECK((camera_turn(jpeg_with(6, big)) == Turn{false, 1}));
    CHECK((camera_turn(jpeg_with(8, big)) == Turn{false, 3}));
    CHECK(camera_turn(jpeg_with(1, big)) == Turn{} && camera_turn(jpeg_with(9, big)) == Turn{} && camera_turn(jpeg_with(0, big)) == Turn{});
    // Cut off anywhere, or with any byte wrong, it is only not known.
    const Bytes whole = jpeg_with(6, big);
    for (std::size_t n = 0; n <= whole.size(); ++n) {
      const Bytes part(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(n));
      camera_turn(part);
      if (n == whole.size()) break;
      for (const int value : {0, 1, 127, 255}) {
        Bytes wrong = whole;
        wrong[n] = static_cast<unsigned char>(value);
        camera_turn(wrong);
      }
    }
  }
  // The upper left corner of a 3 x 2 picture, for all that EXIF knows.
  const std::vector<Point> corners{{0, 0}, {2, 0}, {2, 1}, {0, 1}, {0, 0}, {1, 0}, {1, 2}, {0, 2}};
  for (std::size_t i = 0; i < corners.size(); ++i)
    CHECK(turned({0, 0}, 3, 2, camera_turn(jpeg_with(static_cast<unsigned char>(i + 1), true))) == corners[i]);
}

void test_order() {
  CHECK(comes_before("photo 2.png", "Photo 10.png") && !comes_before("Photo 10.png", "photo 2.png"));
  CHECK(comes_before("a", "B") && comes_before("a", "a1") && comes_before("a9", "a010"));
  CHECK(comes_before("a01", "a1") != comes_before("a1", "a01") && !comes_before("a", "a"));
  CHECK(comes_before("1", "99999999999999999999999999") && !comes_before("", ""));
  const std::vector<std::filesystem::path> all{"/p/1.png", "/p/2.png", "/p/10.png"};
  CHECK(neighbour(all, "/p/1.png", 1) == "/p/2.png" && neighbour(all, "/p/1.png", -1) == "/p/10.png");
  CHECK(neighbour(all, "/p/10.png", 1) == "/p/1.png" && neighbour({}, "/p/1.png", 1).empty());
  CHECK(neighbour(all, "/p/3.png", 1) == "/p/10.png" && neighbour(all, "/p/3.png", -1) == "/p/2.png");
  CHECK(neighbour(all, "/p/99.png", 1) == "/p/1.png" && neighbour(all, "/p/0.png", -1) == "/p/10.png");
}

void test_formats() {
  CHECK(format_by_name("/a/b.JPeG") == Format::Jpeg && format_by_name("/a/png") == Format::None);
  CHECK(format_of(Bytes{0x89, 'P', 'N', 'G'}, "wrong.jpg") == Format::Png);
  CHECK(format_of(Bytes{'<', 's'}, "a.svg") == Format::Svg && format_of(Bytes{'<', 's'}, "a.png") == Format::None);
  CHECK(format_of({}, "a.png") == Format::None);
}

bool near(double a, double b) { return std::abs(a - b) < 0.001; }

void test_view() {
  View v;
  v.room(800, 600);
  v.picture(1600, 600);
  CHECK(near(v.zoom(), 0.5) && near(v.left(), 0) && near(v.top(), 150) && v.fits() && !v.larger_than_room());
  v.picture(100, 100);
  CHECK(near(v.zoom(), 1) && near(v.left(), 350));  // small ones aren't blown up
  v.picture(1600, 1200);
  v.zoom(2, 200, 100);  // the point under the pointer stays
  CHECK(near(v.zoom(), 1) && near(v.left(), -200) && near(v.top(), -100) && !v.fits());
  v.drag(5000, -5000);
  CHECK(near(v.left(), 0) && near(v.top(), -600));
  v.zoom(1e9, 0, 0);
  CHECK(v.zoom() <= 16 && v.width() <= 30000.5);
  v.zoom(1e-9, 0, 0);
  CHECK(v.zoom() > 0 && near(v.left(), (800 - v.width()) / 2));
  v.fit();
  v.room(400, 600);
  CHECK(near(v.zoom(), 0.25));
  v.room(0, -5);
  v.picture(0, 0);
  CHECK(v.zoom() > 0);
}

}  // namespace

int main() {
  test_camera();
  test_order();
  test_formats();
  test_view();
  return failures == 0 ? 0 : 1;
}
