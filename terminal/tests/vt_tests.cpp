// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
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
      if (is_cluster(cell.ch))
        for (const char32_t c : frame.clusters.at(cell.ch)) append_utf8(row, c);
      else append_utf8(row, cell.ch && cell.ch < kTiles ? cell.ch : U' ');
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
  // A shell writes its prompt anew, counting from where it was: it must not have moved.
  Terminal p(10, 4, 10);
  p.write("0123456789\r\n$ ls    me");
  p.resize(6, 4, true);
  CHECK(shown(p) == "012345|6789|$ ls|");
  p.write("\r\x1b[J$ ls");
  p.resize(12, 4, true);
  CHECK(shown(p) == "0123456789|$ ls||");
  Terminal q(10, 4, 10);  // one of two lines, of which the shell tells
  q.write("\x1b]133;A\x07" "aaaaaaaaaa\r\n$ ");
  q.resize(5, 4, true);
  CHECK(shown(q) == "aaaaa|$||");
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
  CHECK(answer("\x1b[c") == "\x1b[?64;4;6;21;22;28c");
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

void test_names_of_files() {
  Terminal t(40, 4, 10);
  t.write("see my file.png. and src/a.c:12:3: 'b c'");
  const auto has = [&t](Place at, const std::string &wanted, Place from, Place to) {
    for (const Terminal::Name &name : t.names_at(at))
      if (name.text == wanted) return name.from == from && name.to == to;
    return false;
  };
  CHECK(has({0, 8}, "my file.png", {0, 4}, {0, 14}) && has({0, 8}, "file.png", {0, 7}, {0, 14}));
  CHECK(has({0, 22}, "src/a.c", {0, 21}, {0, 27}) && has({0, 36}, "b c", {0, 36}, {0, 38}));
  CHECK(t.names_at({0, 3}).empty() && t.names_at({2, 0}).empty() && t.names_at({99, 0}).empty());
  const auto names = t.names_at({0, 8});
  CHECK(names.size() <= 36 && names.front().text.size() >= names.back().text.size());
}

void test_widths() {
  CHECK(width_of(U'a') == 1 && width_of(U'\n') == -1 && width_of(0x301) == 0 && width_of(U'日') == 2);
  CHECK(width_of(0x1F600) == 2 && width_of(U'─') == 1 && width_of(0x10ffff) == 1);
  CHECK(box_lines(U'┼') && box_lines(U'┼')[0] == 1 && !box_lines(U'╱') && !box_lines(U'a'));
  const unsigned char *half = box_lines(U'╒');  // down single and right double
  CHECK(half && half[0] == 0 && half[1] == 3 && half[2] == 1 && half[3] == 0);
}

void test_emoji() {
  const auto cells = [](std::string_view bytes) {  // how many places it took, and the text
    Terminal t(20, 2, 0);
    t.write(bytes);
    t.write("\x1b[6n");
    return shown(t) + t.take_reply();
  };
  CHECK(cells("👩‍💻x") == "👩‍💻x|\x1b[1;4R");
  CHECK(cells("👍🏽") == "👍🏽|\x1b[1;3R");
  CHECK(cells("🇵🇱🇯🇵") == "🇵🇱🇯🇵|\x1b[1;5R");
  CHECK(cells("❤️x") == "❤️x|\x1b[1;4R");
  CHECK(cells("❤x") == "❤x|\x1b[1;3R");
  CHECK(cells("1️⃣") == "1️⃣|\x1b[1;3R");
  CHECK(cells("\x1b[?2027l👍🏽") == "👍🏽|\x1b[1;5R");  // as programs of old count
  CHECK(cells("👍\x1b[H\x1b[3C🏽") == "👍 🏽|\x1b[1;6R");  // not beside it any more
  // At the end of a line there is no second place.
  CHECK(after("abcdefghi❤️") == "abcdefghi❤️|||");
  Terminal wide(10, 1, 0);
  wide.set_habits({.ambiguous_wide = true});
  wide.write("°\x1b[6n");
  CHECK(wide.take_reply() == "\x1b[1;3R");
}

void test_links() {
  Terminal t(10, 3, 10);
  t.write("ab\x1b]8;id=1;https://nexo.example/a\x1b\\cd\x1b[1mef\x1b]8;;\x07gh");
  Place from, to;
  CHECK(t.link_at({0, 3}, &from, &to) == "https://nexo.example/a");
  CHECK((from == Place{0, 2} && to == Place{0, 5}));
  CHECK(t.link_at({0, 6}).empty());
  t.write("\r\n\x1b]8;;javascript:alert(1)\x07no\x1b]8;;\x07");
  CHECK(t.link_at({1, 0}).empty());
  t.set_habits({.links = false});
  t.write("\r\n\x1b]8;;https://nexo.example\x07no");
  CHECK(t.link_at({2, 0}).empty());
}

void test_clipboard() {
  Terminal t(10, 1, 0);
  t.write("\x1b]52;c;aGVsbG8=\x07");
  const auto copied = t.take_copied();
  CHECK(copied && copied->text == "hello" && !copied->primary);
  t.write("\x1b]52;c;?\x07");
  CHECK(!t.take_copied() && t.take_reply().empty());  // nobody is told what is there
  t.set_habits({.clipboard = false});
  t.write("\x1b]52;c;aGVsbG8=\x07");
  CHECK(!t.take_copied());
}

Frame view(const Terminal &t, int scrolled = 0) {
  Frame frame;
  t.copy_view(scrolled, frame);
  return frame;
}

void test_sixel() {
  Terminal t(10, 4, 10);
  t.set_letter_size(4, 6);
  // Red, 6 wide and 12 high: two letters by two.
  const std::string red = "\x1bPq#1;2;100;0;0#1!6~-!6~\x1b\\";
  t.write("ab" + red);
  Frame frame = view(t);
  CHECK(frame.images.size() == 2);
  const Shown &first = frame.images.at(0);
  CHECK(first.x == 2 && first.y == 0 && first.width == 1.5 && first.height == 1 && first.from_width == 6);
  CHECK(first.image->width == 6 && first.image->height == 12);
  CHECK(first.image->pixels[0] == 255 && first.image->pixels[1] == 0 && first.image->pixels[3] == 255);
  CHECK(frame.cursor_y == 1 && frame.cursor_x == 2);
  CHECK(t.text({0, 0}, {1, 9}) == "ab\n");
  t.write("\x1b[1;3Hx");  // what is written there replaces a piece
  frame = view(t);
  CHECK(frame.images.at(0).x == 3 && frame.images.at(0).from_x == 4);
  t.write("\x1b[4;1H\n");
  CHECK(view(t).images.size() == 1 && view(t, 1).images.size() == 2);  // it scrolls with the text
  t.resize(3, 4);
  CHECK(t.sound());
  t.write("\x1b[2J\x1b[H\x1b[?80h" + red + "\x1b[6n");
  CHECK(t.take_reply() == "\x1b[1;1R" && view(t).images.size() == 2);
  t.write("\x1b[2J\x1bPq\"1;1;99999;99999#1~\x1b\\");  // a size that can't be
  CHECK(view(t).images.at(0).image->width == 1);
  t.set_habits({.images = false});
  t.write("\x1b[2J" + red + "\x1b[c");
  CHECK(view(t).images.empty() && t.take_reply().find(";4;") == std::string::npos);
}

void test_kitty() {
  Terminal t(10, 4, 10);
  t.set_letter_size(1, 1);
  const auto put = [&t](const std::string &what) {
    t.write("\x1b_G" + what + "\x1b\\");
    return t.take_reply();
  };
  const std::string png = "iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAYAAAD0In+KAAAAD0lEQVR4nGP4z8DwHwgbABB5A359Y87XAAAAAElFTkSuQmCC";
  CHECK(put("a=q,i=31,s=1,v=1,f=24;AAAA") == "\x1b_Gi=31;OK\x1b\\");
  CHECK(put("a=q,i=31,s=1,v=2,f=24;AAAA").find("EINVAL") != std::string::npos);
  CHECK(put("a=q,i=31,t=f;L2V0Yy9wYXNzd2Q=").find("EINVAL") != std::string::npos);  // no files
  CHECK(put("a=T,i=5,f=100,c=3,r=2,z=-1;" + png) == "\x1b_Gi=5;OK\x1b\\");
  Frame frame = view(t);
  CHECK(frame.images.size() == 1 && frame.cursor_x == 3 && frame.cursor_y == 1);
  const Shown shown = frame.images.at(0);
  CHECK(shown.width == 3 && shown.height == 2 && shown.depth == -1 && shown.image->width == 2);
  CHECK(shown.image->pixels[4] == 0 && shown.image->pixels[5] == 128 && shown.image->pixels[7] == 128);
  t.write("\x1b[Hover\x1b[4;1H\n\n");  // text doesn't replace it, and it scrolls
  CHECK(view(t).images.empty() && view(t, 2).images.size() == 1);
  // In parts, and packed.
  CHECK(put("a=t,i=6,s=2,v=2,f=24,o=z,m=1;eJxjZGJm").empty());
  CHECK(put("m=0;hCEAAKAAGQ==") == "\x1b_Gi=6;OK\x1b\\");
  CHECK(put("a=p,i=6,p=1,C=1").find("OK") != std::string::npos && view(t).images.size() == 1);
  CHECK(put("a=p,i=6,p=1,C=1").find("OK") != std::string::npos && view(t).images.size() == 1);  // the same one again
  CHECK(view(t).cursor_x == 0);
  put("a=d,d=i,i=6");
  CHECK(view(t).images.empty() && put("a=p,i=6").find("OK") != std::string::npos);
  put("a=d,d=I,i=6");
  CHECK(view(t).images.empty() && put("a=p,i=6").find("ENOENT") != std::string::npos);
  put("a=T,i=7,f=100,q=2;" + png);
  t.write("\x1b[?1049h");
  CHECK(view(t).images.empty());
  put("a=T,i=8,f=100,q=2;" + png);
  t.write("\x1b[?1049l");
  CHECK(view(t).images.size() == 1);
  t.resize(5, 4);
  CHECK(view(t).images.size() == 1);
  t.write("\x1b[2J");
  CHECK(view(t).images.empty());
}

// Whatever programs write, nothing breaks: for the sanitizers.
void test_anything() {
  std::mt19937 random(1);
  const auto up_to = [&random](unsigned n) { return static_cast<int>(random() % n); };
  const char *const pieces[] = {"\x1b[", "\x1b]", "\x1b", ";", ":", "?", "h", "l", "m", "H", "r", "J", "K", "L", "M",
                                "P", "@", "S", "T", "X", "1049", "\x1b[?69h", "\x1b[?6h", "\x1b[?1045h", "s", "$v", "$x", "$z", "'}", "'~", "\x1b""6", "\x1b""9", "\x1bV", "\x1b[1\"q", "日", "\u0301", "\n", "\r", "\t", "\b", "\x07", "9999",
                                "0", "6", "4", "b", "A", "B", "38", "2", "5", "ordinary text", "\x1b(0", "\x0e", "\x1b#8",
                                "👩", "\u200d", "💻", "🇵", "\ufe0f", "❤", "\x1b\\", "\x1b]8;;http://a\x07", "\x1bPq", "#1~~~~", "!200~", "-", "-", "$",
                                "\x1b[?80h", "\x1b[?80l", "\x1b[?8452h", "\x1b[?1049h", "\x1b[?1049l", "\x1b_Ga=T,i=1,s=1,v=2,c=4,r=3;AAAAAAAAAAA=\x1b\\",
                                "\x1b_Ga=p,i=1,p=2,X=3,Y=2\x1b\\", "\x1b_Ga=d,d=c\x1b\\", "\x1b_Ga=d,d=I,i=1\x1b\\", "\x1b_Ga=T,f=24,s=9"};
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
      t.names_at(inside);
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
  test_names_of_files();
  test_widths();
  test_emoji();
  test_links();
  test_clipboard();
  test_sixel();
  test_kitty();
  test_anything();
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
