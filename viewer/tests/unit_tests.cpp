// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "decoders.hpp"
#include "pictures.hpp"
#include "view.hpp"

using namespace nexo;


namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

using Data = std::vector<unsigned char>;

Data jpeg_with(unsigned char orientation, bool big) {
  Data b{0xFF, 0xD8, 0xFF, 0xE0, 0, 4, 1, 2, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0};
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
    const Data whole = jpeg_with(6, big);
    for (std::size_t n = 0; n <= whole.size(); ++n) {
      const Data part(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(n));
      camera_turn(part);
      if (n == whole.size()) break;
      for (const int value : {0, 1, 127, 255}) {
        Data wrong = whole;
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
  CHECK(format_by_name("/a/b.JPeG") == Format::Jpeg && format_by_name("/a/png") == Format::Unknown);
  CHECK(format_of(Data{0x89, 'P', 'N', 'G'}, "wrong.jpg") == Format::Png);
  CHECK(format_of(Data{'<', 's'}, "a.svg") == Format::Svg && format_of(Data{'<', 's'}, "a.png") == Format::Unknown);
  CHECK(format_of({}, "a.png") == Format::Unknown);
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

Data text(const std::string &s) { return {s.begin(), s.end()}; }

// All points, as "rrggbbaa ".
std::string points(const Decoded &d) {
  std::string out;
  if (d.frames.empty()) return "none";
  const Points &p = d.frames.front();
  for (int i = 0; i < p.w * p.h * Points::kDepth; ++i) {
    char hex[4];
    std::snprintf(hex, sizeof hex, "%02x%s", static_cast<unsigned>(p.rgba[static_cast<std::size_t>(i)]), i % 4 == 3 ? " " : "");
    out += hex;
  }
  return out;
}

void test_netpbm() {
  CHECK(points(decode_netpbm(text("P1\n# no\n3 1\n101"))) == "000000ff ffffffff 000000ff ");
  CHECK(points(decode_netpbm(text("P2 2 1 10 0 #x\n 10"))) == "000000ff ffffffff ");
  CHECK(points(decode_netpbm(text("P3\n1 1\n255\n1 2 300"))) == "0102ffff ");
  CHECK(points(decode_netpbm(text("P4 9 1\n\x80\x80"))).starts_with("000000ff ffffffff "));
  CHECK(points(decode_netpbm(text("P6 1 1 255\nabc"))) == "616263ff ");
  CHECK(points(decode_netpbm(text(std::string("P5 1 1 65535\n\xff\xff", 15)))) == "ffffffff ");
  CHECK(points(decode_netpbm(text("P7\nWIDTH 1\nHEIGHT 1\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\nabcd"))) == "61626364 ");
  for (const char *bad : {"P", "P3", "P6 1 1", "P6 1 1 0\nabc", "P6 0 1 255\nabc", "P6 99999999999 99999999999 255\nabc", "P5 -1 1 255\na",
                          "P5 1 1 70000\nab", "P7\nENDHDR\n", "P7\nWIDTH 1\nHEIGHT 1\nDEPTH 9\nMAXVAL 255\nENDHDR\nabcdefghi", "P9 1 1 1 1"})
    CHECK(decode_netpbm(text(bad)).frames.empty());
}

void test_qoi() {
  // Two points of one colour, one that differs a little, one seen before.
  const Data file{'q', 'o', 'i', 'f', 0, 0, 0, 4, 0, 0, 0, 1, 4, 0, 0xFE, 10, 20, 30, 0xC0, 0x7A, 0x3F & ((10 * 3 + 20 * 5 + 30 * 7 + 255 * 11) % 64)};
  CHECK(points(decode_qoi(file)) == "0a141eff 0a141eff 0b141eff 0a141eff ");
  for (std::size_t n = 0; n < file.size(); ++n) decode_qoi(Data(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n)));
  Data huge = file;
  huge[4] = 0xFF;
  CHECK(decode_qoi(huge).frames.empty());
}

void test_gif_count() {
  Data gif = text(std::string("GIF89a\1\0\1\0\0\0\0", 13));
  const Data frame{0x21, 0xF9, 4, 0, 0, 0, 0, 0, 0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 1, 0};
  for (int i = 0; i < 3; ++i) gif.insert(gif.end(), frame.begin(), frame.end());
  CHECK(count_gif_frames(gif) == 3);
  gif.push_back(0x3B);
  CHECK(count_gif_frames(gif) == 3 && count_gif_frames(Data{}) == 0);
}

// Whatever is broken, nothing is read or written where it shouldn't be; for the sanitizers.
void test_noise() {
  unsigned state = 1;
  const auto next = [&state] { return static_cast<unsigned char>((state = state * 1103515245U + 12345U) >> 16); };
  const std::vector<Data> starts{text("P6 9 9 255\n"), text("P1 9 9 "), text("P7\n"), text(std::string("qoif\0\0\0\7\0\0\0\7\4\0", 14)),
                                 text(std::string("II*\0\10\0\0\0", 8)), text(std::string("RIFF\100\0\0\0WEBPVP8 ", 16)),
                                 text(std::string("\0\0\0\40ftypavif", 12)), text(std::string("GIF89a\1\0\1\0\200\0\0", 13))};
  for (int round = 0; round < 300; ++round)
    for (Data data : starts) {
      for (int i = 0; i < 200; ++i) data.push_back(next());
      for (const auto decode : {decode_netpbm, decode_qoi, decode_tiff}) decode(data);
      for (const auto decode : {decode_webp, decode_avif}) decode(data, kAllPictures);
      count_gif_frames(data);
    }
}

}  // namespace

int main() {
  test_netpbm();
  test_qoi();
  test_gif_count();
  test_noise();
  test_camera();
  test_order();
  test_formats();
  test_view();
  return failures == 0 ? 0 : 1;
}
