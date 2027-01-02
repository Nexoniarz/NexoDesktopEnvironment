// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "picture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <tuple>

namespace nexo {

namespace {

constexpr std::uint32_t kOpaque = 0xff000000U;

std::uint32_t mix(std::uint32_t a, std::uint32_t b, unsigned part_of_b, unsigned whole) {
  std::uint32_t out = 0;
  for (const int shift : {0, 8, 16})
    out |= ((a >> shift & 0xffU) * (whole - part_of_b) + (b >> shift & 0xffU) * part_of_b) / whole << shift;
  return out;
}

// The signs that fonts for programmers draw together.
constexpr bool is_sign(char32_t c) {
  constexpr std::u32string_view kSigns = U"!#$%&*+-./:;<=>?@\\^_|~";
  return c < 0x80 && kSigns.find(c) != std::u32string_view::npos;
}
constexpr auto kIsSign = [] {
  std::array<bool, 0x80> out{};
  for (char32_t c = 0; c < out.size(); ++c) out[c] = is_sign(c);
  return out;
}();
constexpr int kLongestLigature = 16;  // longer rows of signs are lines that somebody drew

class Maker {
 public:
  Maker(const vt::Frame &frame, const vt::Palette &palette, const Look &look, Font &font, Picture &out)
      : frame_(frame), palette_(palette), look_(look), font_(font), out_(out), quads_(out.quads) {}

  void make() {
    quads_.clear();
    out_.images.clear();
    out_.behind.reset();
    out_.blinks = false;
    ground_ = frame_.reversed ? palette_.text : palette_.ground;
    text_ = frame_.reversed ? palette_.ground : palette_.text;
    if (look_.behind) behind(look_.behind);
    plain(0, 0, look_.width, look_.height, ground_, static_cast<std::uint32_t>(std::clamp(look_.opacity, 0.0, 1.0) * 255) << 24);
    if (look_.selection) std::tie(first_, last_) = std::minmax(look_.selection->from, look_.selection->to);
    for (int y = 0; y < frame_.rows; ++y) grounds(y);
    out_.letters = quads_.size();
    const bool shown = frame_.cursor_visible && frame_.cursor_y >= 0 && frame_.cursor_y < frame_.rows;
    for (int y = 0; y < frame_.rows; ++y)
      for (int x = 0; x < frame_.columns;) x += letters(x, y, shown && y == frame_.cursor_y ? frame_.cursor_x : -1);
    out_.top = quads_.size();
    images();
    cursor();
    if (look_.aside) plain(0, 0, look_.width, look_.height, ground_, 0x50000000U);
    if (look_.flash > 0) plain(0, 0, look_.width, look_.height, text_, static_cast<std::uint32_t>(look_.flash * 255) << 24);
    bar();
  }

 private:
  struct Colours {
    std::uint32_t text, ground;
  };

  const vt::Cell &cell(int x, int y) const { return frame_.cells[static_cast<std::size_t>(y * frame_.columns + x)]; }

  std::uint32_t rgb(vt::Colour colour, std::uint32_t otherwise) const {
    if ((colour & vt::kColourKind) == vt::kIndexed) return palette_.colours[colour & 0xffU];
    if ((colour & vt::kColourKind) == vt::kDirect) return colour & 0xffffffU;
    return otherwise;
  }

  bool selected(int x, int y) const {
    if (!look_.selection) return false;
    const vt::Place at{frame_.first_line + y, x};
    if (!look_.selection->block) return at >= first_ && at <= last_;
    const auto [left, right] = std::minmax(first_.column, last_.column);
    return at.line >= first_.line && at.line <= last_.line && x >= left && x <= right;
  }

  Colours colours(int x, int y) const {
    const vt::Cell &c = cell(x, y);
    Colours out{rgb(c.fg, text_), rgb(c.bg, ground_)};
    if (c.attributes & vt::kBold) {
      constexpr std::uint32_t kDarkOnes = 8;
      if (c.fg == vt::kDefaultColour) out.text = look_.bold_text.value_or(out.text);
      else if (look_.bright_bold && (c.fg & vt::kColourKind) == vt::kIndexed && (c.fg & 0xffU) < kDarkOnes)
        out.text = palette_.colours[(c.fg & 0xffU) + kDarkOnes];
    }
    if (c.attributes & vt::kInverse) std::swap(out.text, out.ground);
    if (c.attributes & vt::kDim) out.text = mix(out.text, out.ground, 2, 5);
    if (c.attributes & vt::kInvisible) out.text = out.ground;
    if (selected(x, y)) out = {look_.selected_text.value_or(out.text), look_.selected};
    return out;
  }

  int left(int x) const { return look_.margin + x * font_.cell_width(); }
  int top(int y) const { return look_.margin + y * font_.cell_height(); }

  void add(int x, int y, int w, int h, std::uint32_t colour, std::uint32_t kind, int from_x, int from_y) {
    const auto fit = [](int n) { return static_cast<std::int16_t>(std::clamp(n, -0x7fff, 0x7fff)); };
    quads_.push_back({.x = fit(x), .y = fit(y), .w = fit(w), .h = fit(h), .from_x = fit(from_x), .from_y = fit(from_y),
                      .colour = colour, .kind = kind});
  }
  void plain(int x, int y, int w, int h, std::uint32_t colour, std::uint32_t alpha = kOpaque) {
    if (w > 0 && h > 0) add(x, y, w, h, alpha | colour, Quad::Plain, 0, 0);
  }
  void picture(int x, int y, const Glyph &glyph, std::uint32_t colour) {
    if (glyph.w > 0)
      add(x + glyph.x, y + glyph.y, glyph.w, glyph.h, kOpaque | colour, glyph.coloured ? Quad::Image : Quad::Letter,
          glyph.from_x, glyph.from_y);
  }

  // Places beside each other with the same colour are one rectangle.
  void grounds(int y) {
    for (int x = 0; x < frame_.columns;) {
      const std::uint32_t colour = colours(x, y).ground;
      const int from = x;
      while (x < frame_.columns && colours(x, y).ground == colour) ++x;
      if (colour != ground_) plain(left(from), top(y), (x - from) * font_.cell_width(), font_.cell_height(), colour);
    }
  }

  // As large as it has to be to fill the window, and the middle of it.
  void behind(const vt::ImagePtr &image) {
    const double scale = std::max(1.0 * look_.width / image->width, 1.0 * look_.height / image->height);
    const double w = look_.width / scale, h = look_.height / scale;
    out_.behind = Placed{.image = image, .from_x = (image->width - w) / 2, .from_y = (image->height - h) / 2,
                         .from_width = w, .from_height = h, .x = 0, .y = 0,
                         .width = 1.0 * look_.width, .height = 1.0 * look_.height};
  }

  void images() {
    const double top_edge = look_.margin, bottom_edge = top(frame_.rows);
    out_.over = 0;
    for (const vt::Shown &shown : frame_.images) {
      Placed one{.image = shown.image, .from_x = shown.from_x, .from_y = shown.from_y,
                 .from_width = shown.from_width, .from_height = shown.from_height,
                 .x = std::round(look_.margin + shown.x * font_.cell_width()),
                 .y = std::round(look_.margin + shown.y * font_.cell_height()),
                 .width = std::round(shown.width * font_.cell_width()),
                 .height = std::round(shown.height * font_.cell_height())};
      if (one.width <= 0 || one.height <= 0) continue;
      // What is scrolled out isn't seen in the margin.
      const double above = std::max(top_edge - one.y, 0.0), below = std::max(one.y + one.height - bottom_edge, 0.0);
      if (above + below >= one.height) continue;
      const double scale = one.from_height / one.height;
      one.from_y += above * scale;
      one.from_height -= (above + below) * scale;
      one.y += above;
      one.height -= above + below;
      if (shown.depth < 0) ++out_.over;  // they come first
      out_.images.push_back(std::move(one));
    }
  }

  // The letter at x, or the ones that are drawn together with it. Returns how many.
  int letters(int x, int y, int cursor) {
    const vt::Cell &first = cell(x, y);
    if (first.ch < kIsSign.size() && kIsSign[first.ch] && look_.ligatures) {
      int end = x + 1;
      const auto goes_on = [&](const vt::Cell &c) {
        return c.ch < kIsSign.size() && kIsSign[c.ch] && c.attributes == first.attributes;
      };
      while (end < frame_.columns && goes_on(cell(end, y))) ++end;
      const int count = end - x;
      if (count > kLongestLigature) {
        for (int i = x; i < end; ++i) letter(i, y);
        return count;
      }
      // Under the cursor each sign is seen alone, and one has one colour.
      const std::uint32_t colour = colours(x, y).text;
      for (int i = x; i < end; ++i)
        if (i == cursor || (i > x && colours(i, y).text != colour)) end = std::max(i, x + 1);
      if (end - x > 1 && together(x, end, y, colour)) return end - x;
      letter(x, y);
      return 1;
    }
    letter(x, y);
    return 1;
  }

  // As one picture, if the font has something for them.
  bool together(int x, int end, int y, std::uint32_t colour) {
    std::u32string text;
    for (int i = x; i < end; ++i) text += cell(i, y).ch;
    const std::uint16_t attributes = cell(x, y).attributes;
    const Glyph *glyph = font_.ligature(text, attributes & vt::kBold, attributes & vt::kItalic);
    if (!glyph) {  // the others needn't be asked again: a part of them has none that wasn't seen now
      for (int i = x; i < end; ++i) letter(i, y);
      return true;
    }
    if (hidden(cell(x, y))) return true;
    picture(left(x), top(y), *glyph, colour);
    for (int i = x; i < end; ++i) lines(i, y, colour);
    return true;
  }

  bool hidden(const vt::Cell &c) {
    if (!(c.attributes & vt::kBlink)) return false;
    out_.blinks = true;
    return !look_.blinking_on;
  }

  void letter(int x, int y) {
    const vt::Cell &c = cell(x, y);
    if (c.ch == 0 && !(c.attributes & kLines) && !linked(x, y)) return;
    if (hidden(c)) return;
    const std::uint32_t colour = colours(x, y).text;
    glyph(c, left(x), top(y), colour);
    lines(x, y, colour);
  }

  static constexpr std::uint16_t kLines = vt::kUnderlineBits | vt::kStrike | vt::kOverline;
  bool linked(int x, int y) const {
    const vt::Place at{frame_.first_line + y, x};
    return look_.link && at >= look_.link->first && at <= look_.link->second;
  }

  void glyph(const vt::Cell &c, int x, int y, std::uint32_t colour) {
    if (c.ch == 0 || c.ch == U' ' || c.ch >= vt::kTiles) return;
    const bool bold = c.attributes & vt::kBold, italic = c.attributes & vt::kItalic, wide = c.attributes & vt::kWide;
    if (c.ch < vt::kClusters) return picture(x, y, font_.glyph({&c.ch, 1}, bold, italic, wide), colour);
    const auto found = frame_.clusters.find(c.ch);
    if (found != frame_.clusters.end()) picture(x, y, font_.glyph(found->second, bold, italic, wide), colour);
  }

  void lines(int column, int row, std::uint32_t colour) {
    const vt::Cell &c = cell(column, row);
    const bool linked = this->linked(column, row);
    if (!(c.attributes & kLines) && !linked) return;
    const int x = left(column), y = top(row);
    const int w = font_.cell_width(), line = font_.line(), under = y + font_.underline();
    if (c.attributes & vt::kStrike) plain(x, y + font_.strike(), w, line, colour);
    if (c.attributes & vt::kOverline) plain(x, y, w, line, colour);
    vt::Underline kind = c.underline();
    if (linked && kind == vt::Underline::Off) kind = vt::Underline::Single;
    switch (kind) {
      case vt::Underline::Off: break;
      case vt::Underline::Double:
        plain(x, under - 2 * line, w, line, colour);
        plain(x, under, w, line, colour);
        break;
      case vt::Underline::Curly: picture(x, y, font_.wave(), colour); break;
      case vt::Underline::Dotted:
        for (int i = 0; i < w; i += 2 * line) plain(x + i, under, std::min(line, w - i), line, colour);
        break;
      case vt::Underline::Dashed: plain(x + w / 6, under, w - w / 3, line, colour); break;
      case vt::Underline::Single:
      default: plain(x, under, w, line, colour);
    }
  }

  void cursor() {
    if (!frame_.cursor_visible || frame_.cursor_y >= frame_.rows || frame_.cursor_y < 0) return;
    if (look_.focused && !look_.cursor_on) return;
    int column = frame_.cursor_x;
    if (column > 0 && cell(column, frame_.cursor_y).attributes & vt::kWideRest) --column;
    const vt::Cell &c = cell(column, frame_.cursor_y);
    const int x = left(column), y = top(frame_.cursor_y), h = font_.cell_height(), line = font_.line();
    const int w = c.attributes & vt::kWide ? 2 * font_.cell_width() : font_.cell_width();
    const std::uint32_t colour = palette_.cursor;
    if (!look_.focused) {
      plain(x, y, w, line, colour);
      plain(x, y + h - line, w, line, colour);
      plain(x, y + line, line, h - 2 * line, colour);
      plain(x + w - line, y + line, line, h - 2 * line, colour);
    } else if (look_.shape == vt::CursorForm::Bar) {
      plain(x, y, line + 1, h, colour);
    } else if (look_.shape == vt::CursorForm::Underline) {
      plain(x, y + h - line - 1, w, line + 1, colour);
    } else {
      plain(x, y, w, h, colour);
      if (!(c.attributes & vt::kInvisible)) glyph(c, x, y, look_.cursor_text.value_or(ground_));
    }
  }

  void bar() {
    const Handle handle = scroll_handle(look_, frame_.history, frame_.rows);
    if (handle.h == 0 || look_.bar <= 0) return;
    constexpr double kStrength = 0.45;
    const auto alpha = static_cast<std::uint32_t>(std::clamp(look_.bar, 0.0, 1.0) * kStrength * 255);
    const int side = std::max(look_.bar_width / 5, 1);
    plain(look_.width - look_.bar_width + side, handle.y, look_.bar_width - 2 * side, handle.h, text_, alpha << 24);
  }

  const vt::Frame &frame_;
  const vt::Palette &palette_;
  const Look &look_;
  Font &font_;
  Picture &out_;
  std::vector<Quad> &quads_;
  std::uint32_t ground_ = 0, text_ = 0;
  vt::Place first_, last_;
};

}  // namespace

Handle scroll_handle(const Look &look, int history, int rows) {
  if (history <= 0 || look.height <= 0) return {};
  const int least = std::min(3 * look.bar_width, look.height);
  const auto part = static_cast<std::int64_t>(look.height) * rows / (history + rows);
  const int h = std::max(static_cast<int>(part), least);
  return {static_cast<int>(static_cast<std::int64_t>(look.height - h) * (history - look.scrolled) / history), h};
}

void make_picture(const vt::Frame &frame, const vt::Palette &palette, const Look &look, Font &font,
                  Picture &out) {
  // The atlas may have become full on the way, and what was taken out of it is wrong.
  for (int tries = 0; tries < 3; ++tries) {
    const unsigned generation = font.atlas().generation();
    Maker(frame, palette, look, font, out).make();
    if (font.atlas().generation() == generation) return;
  }
}

}  // namespace nexo
