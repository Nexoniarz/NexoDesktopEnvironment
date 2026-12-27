// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Tests of the terminal without a window.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

#include "vt/terminal.hpp"

using namespace nexo::vt;

namespace {

int failures = 0;

void check(bool good, const char *what, int line) {
  if (good) return;
  std::fprintf(stderr, "line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(what) check((what), #what, __LINE__)

// The screen as text, with "|" between rows and no spaces at their ends.
std::string shown(const Terminal &t, int scrolled = 0) {
  Frame frame;
  t.copy_view(scrolled, frame);
  std::string out;
  for (int y = 0; y < frame.rows; ++y) {
    std::string row;
    for (int x = 0; x < frame.columns; ++x) {
      const Cell &cell = frame.cells[static_cast<std::size_t>(y * frame.columns + x)];
      if (cell.attributes & kWideRest) continue;
      if (cell.ch >= kClusters)
        for (const char32_t c : frame.clusters.at(cell.ch)) append_utf8(row, c);
      else append_utf8(row, cell.ch ? cell.ch : U' ');
    }
    row.resize(row.find_last_not_of(' ') + 1);
    out += (y ? "|" : "") + row;
  }
  return out;
}

Cell cell_at(const Terminal &t, int x, int y) {
  Frame frame;
  t.copy_view(0, frame);
  return frame.cells[static_cast<std::size_t>(y * frame.columns + x)];
}

std::string after(std::string_view bytes, int columns = 10, int rows = 4) {
  Terminal t(columns, rows, 100);
  t.write(bytes);
  return shown(t);
}

std::string answer(std::string_view bytes) {
  Terminal t(80, 24, 0);
  t.write(bytes);
  return t.take_reply();
}

void test_text() {
  CHECK(after("ab\r\ncd") == "ab|cd||");
  CHECK(after("0123456789") == "0123456789|||");
  CHECK(after("0123456789ab") == "0123456789|ab||");
  CHECK(after("0123456789\r\nab") == "0123456789|ab||");  // the wrap is still pending
  CHECK(after("0123456789\bX") == "01234567X9|||");
  CHECK(after("\x1b[?7l0123456789abc") == "012345678c|||");
  CHECK(after("a\tb\x1b[Zc") == "a       c|||");
  CHECK(after("0123456789\tx") == "0123456789|x||");
  CHECK(after("zażółć") == "zażółć|||");
  CHECK(after("\xc5") == "|||");
  CHECK(after("\xc5""a\xff\xe0\x80\x80") == "\ufffda\ufffd\ufffd|||");
  CHECK(after("日本") == "日本|||");
  CHECK(after("012345678日") == "012345678|日||");
  CHECK(after("日本\x1b[2Gx") == " x本|||");  // half a letter doesn't stay
  CHECK(after("日本\x1b[3Gx") == "日x|||");
  CHECK(after("e\u0301x") == "e\u0301x|||");
  CHECK(after("\u0301") == "|||");
  CHECK(after("\x1b(0qx\x1b(Bq") == "─│q|||");
  CHECK(after("a\x1b[3b") == "aaaa|||");
  Terminal t(4, 2, 0);
  t.write("\xc5");
  t.write("\x82");  // one letter in two parts
  CHECK(shown(t) == "ł|");
}

void test_editing() {
  CHECK(after("abcdef\x1b[3G\x1b[2P") == "abef|||");
  CHECK(after("abcdef\x1b[3G\x1b[2@") == "ab  cdef|||");
  CHECK(after("abcdef\x1b[3G\x1b[2X") == "ab  ef|||");
  CHECK(after("abcdef\x1b[3G\x1b[K") == "ab|||");
  CHECK(after("abcdef\x1b[3G\x1b[1K") == "   def|||");
  CHECK(after("abc\x1b[4hX\x1b[1GY") == "YabcX|||");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[2H\x1b[L") == "1||2|3");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[2H\x1b[M") == "1|3|4|");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[H\x1b[M") == "2|3|4|");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[2;3r\x1b[3H\nX") == "1|3|X|4");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[2;3r\x1b[2H\x1bMX") == "1|X|2|4");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[2H\x1b[J") == "1|||");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[S") == "2|3|4|");
  CHECK(after("1\r\n2\r\n3\r\n4\x1b[T") == "|1|2|3");
  CHECK(after("\x1b[2;3r\x1b[?6hX\x1b[9;1HY") == "|X|Y|");
  CHECK(after("a\x1b""7bc\x1b""8X") == "aXc|||");
  CHECK(after("\x1b[99999999999;5Hx") == "|||    x");
}

void test_history() {
  Terminal t(10, 2, 3);
  t.write("1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n7");
  CHECK(shown(t) == "6|7");
  CHECK(t.history() == 3);
  CHECK(shown(t, 3) == "3|4");
  CHECK(shown(t, 99) == "3|4");
  CHECK(t.first_line() == 2 && t.screen_line() == 5);
  CHECK(t.text({2, 0}, {6, 9}) == "3\n4\n5\n6\n7");
  t.write("\x1b[?1049h\x1b[Hfull");
  CHECK(shown(t) == "full|" && t.history() == 0);
  t.write("\r\na\r\nb\r\nc\x1b[?1049l");
  CHECK(shown(t) == "6|7" && t.history() == 3);
  t.write("!");
  CHECK(shown(t) == "6|7!");
  t.write("\x1b[3J");
  CHECK(t.history() == 0 && shown(t) == "6|7!");
  // A status line below the region stays while the rest goes into the history.
  Terminal s(10, 3, 10);
  s.write("\x1b[3Hstatus\x1b[1;2r\x1b[1H1\r\n2\r\n3\r\n4");
  CHECK(shown(s) == "3|4|status" && s.history() == 2 && shown(s, 2) == "1|2|3");
}

void test_resizing() {
  Terminal t(10, 3, 100);
  t.write("0123456789abcde\r\n$ ");
  t.resize(5, 3);
  CHECK(shown(t) == "56789|abcde|$" && t.history() == 1);
  t.write("x");
  CHECK(shown(t) == "56789|abcde|$ x");
  t.resize(20, 3);
  CHECK(shown(t) == "0123456789abcde|$ x|");
  t.write("y");
  CHECK(shown(t) == "0123456789abcde|$ xy|");
  t.resize(20, 1);
  CHECK(shown(t) == "$ xy" && t.history() == 1);
  t.resize(20, 3);
  CHECK(shown(t) == "0123456789abcde|$ xy|");
  Terminal w(6, 2, 10);
  w.write("ab日本");
  w.resize(5, 2);
  CHECK(shown(w) == "ab日|本");
  w.resize(6, 2);
  CHECK(shown(w) == "ab日本|");
  w.resize(1, 1);
  w.resize(6, 2);
  // The alternate screen isn't wrapped, but what is under it is.
  Terminal a(10, 2, 10);
  a.write("0123456789\x1b[?1049h\x1b[Habc");
  a.resize(5, 2);
  CHECK(shown(a) == "abc|");
  a.write("\x1b[?1049l");
  CHECK(shown(a) == "01234|56789");
}

void test_style() {
  Terminal t(20, 2, 0);
  t.write("\x1b[1;3;38;5;200;48;2;1;2;3mA\x1b[38:2::9:8:7;4:3mB\x1b[0;91;102mC\x1b[mD\x1b[58;5;1mE\x1b[22;1mF");
  CHECK(cell_at(t, 0, 0) == (Cell{.ch = U'A', .fg = indexed(200), .bg = direct(0x010203), .attributes = kBold | kItalic}));
  CHECK(cell_at(t, 1, 0).fg == direct(0x090807) && cell_at(t, 1, 0).underline() == Underline::Curly);
  CHECK(cell_at(t, 2, 0) == (Cell{.ch = U'C', .fg = indexed(9), .bg = indexed(10), .attributes = 0}));
  CHECK(cell_at(t, 3, 0) == Cell{.ch = U'D'});
  CHECK(cell_at(t, 4, 0) == Cell{.ch = U'E'});  // not blinking from its 5
  CHECK(cell_at(t, 5, 0).attributes == kBold);
  t.write("\x1b[44m\x1b[2J");
  CHECK(cell_at(t, 9, 1).bg == indexed(4));
}

void test_answers() {
  CHECK(answer("\x1b[c") == "\x1b[?64;6;21;22;28c");
  CHECK(answer("\x1b[5n\x1b[3;7H\x1b[6n") == "\x1b[0n\x1b[3;7R");
  CHECK(answer("\x1b[?2026$p\x1b[?2026h\x1b[?2026$p\x1b[?9999$p") == "\x1b[?2026;2$y\x1b[?2026;1$y\x1b[?9999;0$y");
  CHECK(answer("\x1b[18t") == "\x1b[8;24;80t");
  CHECK(answer("\x1b]11;#102030\x07\x1b]11;?\x1b\\") == "\x1b]11;rgb:1010/2020/3030\x1b\\");
  CHECK(answer("\x1b]4;1;rgb:f/0/8080\x07\x1b]4;1;?\x07") == "\x1b]4;1;rgb:ffff/0000/8080\x1b\\");
  CHECK(answer("\x1b]4;999;?\x07\x1b]4;x;?\x07\x1b]11;#zz\x07") == "");
  CHECK(answer("\x1b]2;evil\nname\x07\x1b[21t") == "");  // a title is never typed back
}

void test_names() {
  Terminal t(20, 2, 0);
  t.write("\x1b]0;hello \x1b\\x\x1b]7;file:///a%20b\x07");
  CHECK(t.title() == "hello " && t.folder() == "/a b" && shown(t) == "x|");
  t.write("\x1b]7;file://somewhere.else/etc\x07");
  CHECK(t.folder().empty());
  t.write("\x1b[22t\x1b]2;other\x07\x1b[23t");
  CHECK(t.title() == "hello ");
  t.write("\x1bPignored\x1b\\\x1b_this too\x1b\\y\x07");
  CHECK(shown(t) == "xy|" && t.take_bell() && !t.take_bell());
}

void test_reading() {
  Terminal t(12, 5, 10);
  t.write("see https://a.b/c?d=(e)). x\r\nfoo-bar baz");
  // It is on two lines: "see https://" and "a.b/c?d=(e))" and ". x".
  Place from, to;
  CHECK(t.link_at({1, 2}, &from, &to) == "https://a.b/c?d=(e)");
  CHECK(from == (Place{0, 4}) && to == (Place{1, 10}));
  CHECK(t.link_at({0, 1}).empty());
  CHECK(t.link_at({3, 0}).empty());
  CHECK(t.word_at({3, 5}) == (std::pair{Place{3, 0}, Place{3, 6}}));
  CHECK(t.line_at({1, 3}) == (std::pair{Place{0, 0}, Place{2, 11}}));
  CHECK(t.text({0, 0}, {2, 11}) == "see https://a.b/c?d=(e)). x");
  CHECK(t.text({0, 1}, {3, 2}, true) == "ee\n.b\n x\noo");
  CHECK(t.find(U"BAR", {0, 0}, false) == (std::pair{Place{3, 4}, Place{3, 6}}));
  CHECK(t.find(U"//a.", {3, 0}, true) == (std::pair{Place{0, 10}, Place{1, 1}}));
  CHECK(!t.find(U"bar", {3, 5}, false) && !t.find(U"nothing", {4, 0}, true));
}

void test_widths() {
  CHECK(width_of(U'a') == 1 && width_of(U'\n') == -1 && width_of(0x301) == 0 && width_of(U'日') == 2);
  CHECK(width_of(0x1F600) == 2 && width_of(U'─') == 1 && width_of(0x10ffff) == 1);
  CHECK(box_lines(U'┼') && box_lines(U'┼')[0] == 1 && !box_lines(U'╱') && !box_lines(U'a'));
  const unsigned char *half = box_lines(U'╒');  // down single and right double
  CHECK(half && half[0] == 0 && half[1] == 3 && half[2] == 1 && half[3] == 0);
}

// Whatever programs write, nothing breaks: for the sanitizers.
void test_anything() {
  std::mt19937 random(1);
  const auto up_to = [&random](unsigned n) { return static_cast<int>(random() % n); };
  const char *const pieces[] = {"\x1b[", "\x1b]", "\x1b", ";", ":", "?", "h", "l", "m", "H", "r", "J", "K", "L", "M",
                                "P", "@", "S", "T", "X", "1049", "\x1b[?69h", "\x1b[?6h", "\x1b[?1045h", "s", "$v", "$x", "$z", "'}", "'~", "\x1b""6", "\x1b""9", "\x1bV", "\x1b[1\"q", "日", "\u0301", "\n", "\r", "\t", "\b", "\x07", "9999",
                                "0", "6", "4", "b", "A", "B", "38", "2", "5", "ordinary text", "\x1b(0", "\x0e", "\x1b#8"};
  for (int round = 0; round < 60; ++round) {
    Terminal t(1 + up_to(30), 1 + up_to(12), up_to(20));
    for (int i = 0; i < 1500; ++i) {
      if (up_to(10) == 0) t.write(std::string(1, static_cast<char>(up_to(256))));
      else t.write(pieces[static_cast<std::size_t>(up_to(std::size(pieces)))]);
      if (up_to(100) == 0) t.resize(1 + up_to(40), 1 + up_to(15));
      if (up_to(100) != 0) continue;
      CHECK(t.sound());
      Frame frame;
      t.copy_view(up_to(30), frame);
      const Place at{t.first_line() + up_to(30), up_to(40)}, to{t.first_line() + up_to(30), up_to(40)};
      const Place inside{std::min<std::int64_t>(at.line, t.screen_line() + t.rows() - 1), std::min(at.column, t.columns() - 1)};
      t.text(at, to, up_to(2) != 0);
      t.word_at(inside);
      t.link_at(inside);
      t.find(U"te", inside, up_to(2) != 0);
      CHECK(frame.cursor_x < t.columns() && frame.cells.size() == static_cast<std::size_t>(t.columns() * t.rows()));
    }
  }
}

}  // namespace

int main() {
  test_text();
  test_editing();
  test_history();
  test_resizing();
  test_style();
  test_answers();
  test_names();
  test_reading();
  test_widths();
  test_anything();
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
