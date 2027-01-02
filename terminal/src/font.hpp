// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The letters, as pictures in one big picture (an atlas), each drawn once.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "drawings.hpp"

namespace nexo {

struct Glyph {
  int x = 0, y = 0;           // from the top left of its place
  int w = 0, h = 0;           // nothing to be seen if 0
  int from_x = 0, from_y = 0;  // in the atlas
  bool coloured = false;       // a picture of its own, such as an emoji
};

// Pixels are premultiplied RGBA; letters are white, to be tinted.
class Atlas {
 public:
  Atlas();
  int size() const { return size_; }
  const std::vector<std::uint8_t> &pixels() const { return pixels_; }
  // False when it is full.
  bool add(int w, int h, int &x, int &y);
  std::uint8_t *at(int x, int y) { return &pixels_[(static_cast<std::size_t>(y) * static_cast<std::size_t>(size_) + static_cast<std::size_t>(x)) * 4]; }
  void clear(bool larger);

  // The rows that changed since the last call; none if from >= to.
  struct Rows {
    int from, to;
  };
  Rows take_changes();
  unsigned generation() const { return generation_; }  // changes when all glyphs moved

 private:
  int size_;
  std::vector<std::uint8_t> pixels_;
  int x_ = 0, y_ = 0, row_ = 0;  // where the next one goes, and how high this row is
  int changed_from_ = 0, changed_to_ = 0;
  unsigned generation_ = 0;
};

struct FontChoice {
  std::string family;
  double pixels = 15;
  double wide = 1, high = 1;  // how much room a letter has, against what the font says
  bool bold = true;           // or bold letters look like others
};

class Font {
 public:
  explicit Font(const FontChoice &choice);
  ~Font();
  Font(const Font &) = delete;
  Font &operator=(const Font &) = delete;

  int cell_width() const { return width_; }
  int cell_height() const { return height_; }
  int line() const { return line_; }            // how thick lines are
  int underline() const { return underline_; }  // from the top of the place
  int strike() const { return strike_; }

  // `text`: a letter with its marks.
  const Glyph &glyph(std::u32string_view text, bool bold, bool italic, bool wide);
  // Signs that the font draws as one, such as "=>"; nullptr if it draws them as always.
  const Glyph *ligature(std::u32string_view text, bool bold, bool italic);
  const Glyph &wave();
  Atlas &atlas() { return atlas_; }

 private:
  struct Library;
  struct Face;
  struct Style;
  struct Picture;

  Face *face_for(char32_t c, Style &style, bool coloured);
  // Over so many places; `together`: signs that belong to a ligature, each in its place.
  Glyph rasterize(std::u32string_view text, bool bold, bool italic, int places, bool together);
  Style &style_for(bool bold, bool italic) { return *styles_[(bold && bold_ ? 1U : 0U) + (italic ? 2U : 0U)]; }
  Glyph store(const Picture &picture);
  Glyph store(const Mask &mask, int y);

  std::unique_ptr<Library> library_;
  std::vector<std::unique_ptr<Style>> styles_;  // plain, bold, italic, both
  Atlas atlas_;
  double pixels_;
  bool bold_, spread_;  // `spread_`: more or less room than the font wants
  int width_ = 1, height_ = 1, ascent_ = 1, line_ = 1, underline_ = 0, strike_ = 0;
  std::unordered_map<std::uint32_t, Glyph> letters_;  // one character
  std::unordered_map<std::u32string, Glyph> others_;  // and with marks
  Glyph wave_;
};

// The families whose letters are all equally wide.
std::vector<std::string> fixed_width_fonts();

}  // namespace nexo
