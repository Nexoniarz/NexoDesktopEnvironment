// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "font.hpp"

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include <hb-ft.h>
#include <hb.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_SYNTHESIS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string_view>

#include "vt/cell.hpp"

namespace nexo {

namespace {

template <typename T, void (*Free)(T *)>
struct Freed {
  void operator()(T *what) const { Free(what); }
};
using Pattern = std::unique_ptr<FcPattern, Freed<FcPattern, FcPatternDestroy>>;
using FontSet = std::unique_ptr<FcFontSet, Freed<FcFontSet, FcFontSetDestroy>>;

constexpr double kUnit = 64;  // FreeType counts in parts of a pixel

const FcChar8 *text(const char *s) { return reinterpret_cast<const FcChar8 *>(s); }  // only the sign differs

// Whether a letter wants to be a coloured picture; variation selectors say so themselves.
bool wants_colour(std::u32string_view text) {
  constexpr char32_t kAsText = 0xfe0e, kAsEmoji = 0xfe0f;
  if (text.find(kAsEmoji) != std::u32string_view::npos) return true;
  if (text.find(kAsText) != std::u32string_view::npos) return false;
  const char32_t c = text[0];
  return (c >= 0x1f000 && c < 0x20000) || (c >= 0x2300 && c < 0x2c00 && vt::width_of(c) == 2);
}

struct Shaped {
  std::uint32_t glyph;
  double x, y, advance;  // pixels
  bool operator==(const Shaped &) const = default;
};

std::vector<Shaped> shape(hb_font_t *font, std::u32string_view text) {
  hb_buffer_t *buffer = hb_buffer_create();
  hb_buffer_add_utf32(buffer, reinterpret_cast<const std::uint32_t *>(text.data()),  // the same numbers
                      static_cast<int>(text.size()), 0, static_cast<int>(text.size()));
  hb_buffer_guess_segment_properties(buffer);
  // A letter alone stands where it is, whatever its script does.
  if (text.size() == 1) hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
  hb_shape(font, buffer, nullptr, 0);
  unsigned count = 0;
  const hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(buffer, &count);
  const hb_glyph_position_t *positions = hb_buffer_get_glyph_positions(buffer, &count);
  std::vector<Shaped> out;
  for (unsigned i = 0; i < count; ++i)
    out.push_back({infos[i].codepoint, positions[i].x_offset / kUnit, positions[i].y_offset / kUnit,
                   positions[i].x_advance / kUnit});
  hb_buffer_destroy(buffer);
  return out;
}

}  // namespace

// --- the atlas

Atlas::Atlas() : size_(1024) { clear(false); }

void Atlas::clear(bool larger) {
  constexpr int kLargest = 4096;
  if (larger && size_ < kLargest) size_ *= 2;
  pixels_.assign(static_cast<std::size_t>(size_) * static_cast<std::size_t>(size_) * 4, 0);
  x_ = y_ = row_ = 0;
  changed_from_ = 0;
  changed_to_ = size_;
  ++generation_;
}

bool Atlas::add(int w, int h, int &x, int &y) {
  constexpr int kSpace = 1;
  if (w > size_ || h > size_) return false;
  if (x_ + w > size_) {
    x_ = 0;
    y_ += row_ + kSpace;
    row_ = 0;
  }
  if (y_ + h > size_) return false;
  x = x_;
  y = y_;
  x_ += w + kSpace;
  row_ = std::max(row_, h);
  if (changed_from_ >= changed_to_) {
    changed_from_ = y;
    changed_to_ = y + h;
  }
  changed_from_ = std::min(changed_from_, y);
  changed_to_ = std::max(changed_to_, y + h);
  return true;
}

Atlas::Rows Atlas::take_changes() {
  const Rows rows{changed_from_, changed_to_};
  changed_from_ = changed_to_ = 0;
  return rows;
}

// --- the fonts

struct Font::Library {
  FT_Library freetype = nullptr;
  Library() {
    if (!FcInit()) throw std::runtime_error("cannot start Fontconfig");
    if (FT_Init_FreeType(&freetype) != 0) throw std::runtime_error("cannot start FreeType");
  }
  ~Library() { FT_Done_FreeType(freetype); }
  Library(const Library &) = delete;
  Library &operator=(const Library &) = delete;
};

struct Font::Face {
  Face(FT_Library library, const char *file, int index, double pixels, bool make_bold, bool make_italic)
      : bold(make_bold), italic(make_italic), size(pixels) {
    if (FT_New_Face(library, file, index, &face) != 0) throw std::runtime_error("cannot open a font");
    if (FT_IS_SCALABLE(face)) {
      set_size(pixels);
    } else {
      // Pictures of fixed sizes: the smallest that is large enough, or the largest.
      int best = -1;
      for (int i = 0; i < face->num_fixed_sizes; ++i) {
        const auto height = [this](int k) { return static_cast<double>(face->available_sizes[k].y_ppem) / kUnit; };
        if (best < 0 || (height(best) < pixels ? height(i) > height(best) : height(i) >= pixels && height(i) < height(best)))
          best = i;
      }
      if (best < 0 || FT_Select_Size(face, best) != 0) {
        FT_Done_Face(face);
        throw std::runtime_error("a font without letters");
      }
    }
    shaper = hb_ft_font_create_referenced(face);
  }
  ~Face() {
    hb_font_destroy(shaper);
    FT_Done_Face(face);
  }
  Face(const Face &) = delete;
  Face &operator=(const Face &) = delete;

  void set_size(double pixels) {
    if (FT_Set_Char_Size(face, 0, static_cast<FT_F26Dot6>(std::lround(pixels * kUnit)), 72, 72) != 0) return;
    if (shaper) hb_ft_font_changed(shaper);
  }

  FT_Face face = nullptr;
  hb_font_t *shaper = nullptr;
  bool bold, italic;  // which the font hasn't, so they are made
  double size;
};

struct Font::Style {
  struct Choice {
    FcPattern *pattern;  // of `all`
    std::unique_ptr<Face> face;
    bool broken = false;
  };
  Pattern wanted;
  FontSet all;  // the family, and after it what has other characters
  std::vector<Choice> choices;
  bool bold = false, italic = false;
};

// A picture of one or more glyphs in their place; it may reach out of it.
struct Font::Picture {
  int left = 0, top = 0, w = 0, h = 0;
  bool coloured = false;
  std::vector<std::uint8_t> pixels;

  std::uint8_t *at(int x, int y) { return &pixels[static_cast<std::size_t>(y * w + x) * 4]; }
};

Font::Font(const FontChoice &choice)
    : library_(std::make_unique<Library>()), pixels_(choice.pixels), bold_(choice.bold), spread_(choice.wide != 1) {
  const std::string &family = choice.family;
  const double pixels = choice.pixels;
  for (int i = 0; i < 4; ++i) {
    auto style = std::make_unique<Style>();
    style->bold = i & 1;
    style->italic = i & 2;
    style->wanted.reset(FcPatternCreate());
    FcPattern *wanted = style->wanted.get();
    if (!wanted) throw std::bad_alloc();
    FcPatternAddString(wanted, FC_FAMILY, text(family.c_str()));
    FcPatternAddString(wanted, FC_FAMILY, text("monospace"));
    FcPatternAddInteger(wanted, FC_WEIGHT, style->bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(wanted, FC_SLANT, style->italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    FcPatternAddDouble(wanted, FC_PIXEL_SIZE, pixels);
    FcConfigSubstitute(nullptr, wanted, FcMatchPattern);
    FcDefaultSubstitute(wanted);
    styles_.push_back(std::move(style));
  }
  Face *face = face_for(U'M', *styles_[0], false);
  if (!face) throw std::runtime_error("no fonts are installed");
  const FT_Size_Metrics &metrics = face->face->size->metrics;
  if (FT_Load_Char(face->face, U'M', FT_LOAD_DEFAULT) == 0)
    width_ = static_cast<int>(std::lround(static_cast<double>(face->face->glyph->metrics.horiAdvance) / kUnit));
  ascent_ = static_cast<int>(std::ceil(static_cast<double>(metrics.ascender) / kUnit));
  height_ = ascent_ + static_cast<int>(std::ceil(static_cast<double>(-metrics.descender) / kUnit));
  // More room is for both sides of a letter.
  const int high = std::max(static_cast<int>(std::lround(height_ * choice.high)), 1);
  ascent_ += (high - height_) / 2;
  height_ = high;
  width_ = std::max(static_cast<int>(std::lround(width_ * choice.wide)), 1);
  line_ = std::max(static_cast<int>(std::lround(pixels / 15)), 1);
  underline_ = std::min(ascent_ + std::max(line_, 1), height_ - line_);
  strike_ = ascent_ - static_cast<int>(std::lround(pixels * 0.3));
}

Font::~Font() {
  styles_.clear();  // before the library
}

Font::Face *Font::face_for(char32_t c, Style &style, bool wants_colour) {
  if (!style.all) {
    FcResult result = FcResultNoMatch;
    style.all.reset(FcFontSort(nullptr, style.wanted.get(), FcTrue, nullptr, &result));
    if (!style.all) return nullptr;
    for (int i = 0; i < style.all->nfont; ++i) style.choices.push_back({style.all->fonts[i], nullptr});
  }
  const auto open = [&](Style::Choice &choice) -> Face * {
    if (choice.face || choice.broken) return choice.face.get();
    FcChar8 *file = nullptr;
    int index = 0, weight = 0, slant = 0;
    if (FcPatternGetString(choice.pattern, FC_FILE, 0, &file) != FcResultMatch) return nullptr;
    FcPatternGetInteger(choice.pattern, FC_INDEX, 0, &index);
    FcPatternGetInteger(choice.pattern, FC_WEIGHT, 0, &weight);
    FcPatternGetInteger(choice.pattern, FC_SLANT, 0, &slant);
    try {
      choice.face = std::make_unique<Face>(library_->freetype, reinterpret_cast<const char *>(file), index, pixels_,
                                           style.bold && weight < FC_WEIGHT_DEMIBOLD,
                                           style.italic && slant == FC_SLANT_ROMAN);
    } catch (const std::runtime_error &) {
      choice.broken = true;  // the next one has to do
    }
    return choice.face.get();
  };
  const auto has = [c](const Style::Choice &choice) {
    FcCharSet *characters = nullptr;
    return FcPatternGetCharSet(choice.pattern, FC_CHARSET, 0, &characters) == FcResultMatch &&
           FcCharSetHasChar(characters, c);
  };
  const auto coloured = [](const Style::Choice &choice) {
    FcBool colour = FcFalse;
    return FcPatternGetBool(choice.pattern, FC_COLOR, 0, &colour) == FcResultMatch && colour;
  };
  for (const bool colour_first : {true, false}) {
    if (colour_first && !wants_colour) continue;
    for (Style::Choice &choice : style.choices)
      if ((!colour_first || coloured(choice)) && has(choice))
        if (Face *face = open(choice)) return face;
  }
  for (Style::Choice &choice : style.choices)
    if (Face *face = open(choice)) return face;  // it shows that something is missing
  return nullptr;
}

Glyph Font::store(const Picture &picture) {
  Glyph out{.x = picture.left, .y = picture.top, .w = picture.w, .h = picture.h, .coloured = picture.coloured};
  if (picture.w <= 0 || picture.h <= 0) return {};
  if (!atlas_.add(out.w, out.h, out.from_x, out.from_y)) {
    // What was drawn before is drawn again when it is needed.
    letters_.clear();
    others_.clear();
    wave_ = {};
    atlas_.clear(true);
    if (!atlas_.add(out.w, out.h, out.from_x, out.from_y)) return {};
  }
  const auto row = static_cast<std::size_t>(out.w) * 4;
  for (int y = 0; y < out.h; ++y)
    std::memcpy(atlas_.at(out.from_x, out.from_y + y), &picture.pixels[static_cast<std::size_t>(y) * row], row);
  return out;
}

Glyph Font::store(const Mask &mask, int y) {
  Picture picture{.left = 0, .top = y, .w = mask.w, .h = mask.h, .coloured = false, .pixels = {}};
  picture.pixels.reserve(mask.pixels.size() * 4);
  for (const std::uint8_t value : mask.pixels) picture.pixels.insert(picture.pixels.end(), 4, value);
  return store(picture);
}

const Glyph &Font::wave() {
  if (wave_.w == 0) {
    const int height = std::min(std::max(3 * line_ + 1, 4), height_);
    const Glyph made = store(draw_wave(width_, height, line_), std::min(underline_ - line_, height_ - height));
    wave_ = made;
  }
  return wave_;
}

Glyph Font::rasterize(std::u32string_view string, bool bold, bool italic, int places, bool together) {
  const int room = places * width_;
  if (string.size() == 1 && is_drawing(string[0])) return store(draw(string[0], room, height_, line_), 0);
  Face *face = face_for(string[0], style_for(bold, italic), wants_colour(string));
  if (!face) return {};
  const FT_Face ft = face->face;

  const std::vector<Shaped> shaped = shape(face->shaper, string);

  // A letter from another font may be too wide: then it is drawn smaller.
  double advance = 0;
  for (const Shaped &glyph : shaped) advance += glyph.advance;
  double scale = 1;
  if (together) {
    // A glyph for each sign, though most of them may be empty.
  } else if (FT_IS_SCALABLE(ft)) {
    if (advance > room * 1.1 && advance > 0) scale = room / advance;
  } else {
    scale = std::min(room / std::max(advance, 1.0), static_cast<double>(height_) * kUnit / static_cast<double>(std::max(ft->size->metrics.height, FT_Pos{1})));
  }
  const bool scaled_outline = FT_IS_SCALABLE(ft) && scale < 1;
  if (scaled_outline) face->set_size(face->size * scale);

  struct Part {
    int left, top, w, h;
    bool coloured;
    std::vector<std::uint8_t> pixels;
  };
  std::vector<Part> parts;
  double pen = std::max((room - advance * scale) / 2, 0.0);  // in the middle, if it is narrower
  if (std::abs(advance - room) < 1 || together) pen = 0;
  const bool in_places = together && shaped.size() == string.size();  // letters are whole pixels wide, advances aren't
  for (std::size_t i = 0; i < shaped.size(); ++i) {
    if (in_places) pen = static_cast<double>(i) * width_;
    const double x = pen + shaped[i].x * scale;
    const double up = shaped[i].y * scale;
    pen += shaped[i].advance * scale;
    if (FT_Load_Glyph(ft, shaped[i].glyph, FT_LOAD_COLOR | FT_LOAD_TARGET_LIGHT) != 0) continue;
    FT_GlyphSlot slot = ft->glyph;
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
      if (face->bold) FT_GlyphSlot_Embolden(slot);
      if (face->italic) FT_GlyphSlot_Oblique(slot);
    }
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) continue;
    const FT_Bitmap &bitmap = slot->bitmap;
    Part part{.left = static_cast<int>(std::lround(x)) + slot->bitmap_left,
              .top = ascent_ - static_cast<int>(std::lround(up)) - slot->bitmap_top,
              .w = static_cast<int>(bitmap.width), .h = static_cast<int>(bitmap.rows),
              .coloured = bitmap.pixel_mode == FT_PIXEL_MODE_BGRA, .pixels = {}};
    if (part.w <= 0 || part.h <= 0) continue;
    const auto pixel = [&](int px, int py) -> std::array<std::uint8_t, 4> {
      const std::uint8_t *row = bitmap.buffer + static_cast<std::ptrdiff_t>(py) * bitmap.pitch;
      if (part.coloured) return {row[px * 4 + 2], row[px * 4 + 1], row[px * 4], row[px * 4 + 3]};
      const std::uint8_t value = bitmap.pixel_mode == FT_PIXEL_MODE_MONO
                                     ? static_cast<std::uint8_t>(row[px / 8] >> (7 - px % 8) & 1 ? 255 : 0)
                                     : row[px];
      return {value, value, value, value};
    };
    const int full_w = part.w, full_h = part.h;
    if (!FT_IS_SCALABLE(ft) && scale != 1) {
      part.w = std::max(static_cast<int>(std::lround(full_w * scale)), 1);
      part.h = std::max(static_cast<int>(std::lround(full_h * scale)), 1);
      part.left = static_cast<int>(std::lround(x + slot->bitmap_left * scale));
      part.top = (height_ - part.h) / 2;
    }
    part.pixels.resize(static_cast<std::size_t>(part.w) * static_cast<std::size_t>(part.h) * 4);
    // The mean of all the pixels that one is made of.
    for (int y = 0; y < part.h; ++y)
      for (int px = 0; px < part.w; ++px) {
        const int x0 = px * full_w / part.w, x1 = std::max((px + 1) * full_w / part.w, x0 + 1);
        const int y0 = y * full_h / part.h, y1 = std::max((y + 1) * full_h / part.h, y0 + 1);
        std::array<int, 4> sum{};
        for (int sy = y0; sy < y1; ++sy)
          for (int sx = x0; sx < x1; ++sx) {
            const auto value = pixel(sx, sy);
            for (std::size_t k = 0; k < 4; ++k) sum[k] += value[k];
          }
        for (std::size_t k = 0; k < 4; ++k)
          part.pixels[static_cast<std::size_t>(y * part.w + px) * 4 + k] =
              static_cast<std::uint8_t>(sum[k] / ((x1 - x0) * (y1 - y0)));
      }
    parts.push_back(std::move(part));
  }
  if (scaled_outline) face->set_size(face->size);
  if (parts.empty()) return {};

  // All parts in one picture, no further out than the places beside it.
  Picture picture;
  int left = room + width_, top = height_, right = -width_, bottom = 0;
  for (const Part &part : parts) {
    left = std::min(left, part.left);
    top = std::min(top, part.top);
    right = std::max(right, part.left + part.w);
    bottom = std::max(bottom, part.top + part.h);
    picture.coloured |= part.coloured;
  }
  left = std::max(left, -width_ / 2);
  right = std::min(right, room + width_ / 2);
  top = std::max(top, 0);
  bottom = std::min(bottom, height_);
  if (left >= right || top >= bottom) return {};
  picture.left = left;
  picture.top = top;
  picture.w = right - left;
  picture.h = bottom - top;
  picture.pixels.resize(static_cast<std::size_t>(picture.w) * static_cast<std::size_t>(picture.h) * 4);
  for (const Part &part : parts)
    for (int y = std::max(top, part.top); y < std::min(bottom, part.top + part.h); ++y)
      for (int x = std::max(left, part.left); x < std::min(right, part.left + part.w); ++x) {
        const std::uint8_t *from = &part.pixels[static_cast<std::size_t>((y - part.top) * part.w + x - part.left) * 4];
        std::uint8_t *to = picture.at(x - left, y - top);
        for (int k = 0; k < 4; ++k)
          to[k] = static_cast<std::uint8_t>(from[k] + to[k] * (255 - from[3]) / 255);
      }
  return store(picture);
}

const Glyph &Font::glyph(std::u32string_view string, bool bold, bool italic, bool wide) {
  static const Glyph nothing;
  if (string.empty()) return nothing;
  const std::uint32_t style = (bold ? 1U : 0U) | (italic ? 2U : 0U) | (wide ? 4U : 0U);
  if (string.size() == 1) {
    const std::uint32_t key = static_cast<std::uint32_t>(string[0]) << 3 | style;
    const auto known = letters_.find(key);
    if (known != letters_.end()) return known->second;
    const Glyph made = rasterize(string, bold, italic, wide ? 2 : 1, false);  // which may clear letters_
    return letters_[key] = made;
  }
  std::u32string key(string);
  key += static_cast<char32_t>(style);
  const auto known = others_.find(key);
  if (known != others_.end()) return known->second;
  const Glyph made = rasterize(string, bold, italic, wide ? 2 : 1, false);
  return others_[key] = made;
}

const Glyph *Font::ligature(std::u32string_view string, bool bold, bool italic) {
  constexpr std::size_t kMostKept = 1U << 15;
  constexpr std::uint32_t kLigature = 8;  // beside the bits that glyph() has
  if (spread_ || string.empty()) return nullptr;
  std::u32string key(string);
  key += static_cast<char32_t>((bold ? 1U : 0U) | (italic ? 2U : 0U) | kLigature);
  const auto known = others_.find(key);
  if (known != others_.end()) return known->second.w > 0 ? &known->second : nullptr;
  Glyph made;
  if (const Face *face = face_for(string[0], style_for(bold, italic), false)) {
    std::vector<Shaped> alone;
    for (const char32_t c : string) alone.push_back(shape(face->shaper, {&c, 1}).at(0));
    if (shape(face->shaper, string) != alone) made = rasterize(string, bold, italic, static_cast<int>(string.size()), true);
  }
  if (others_.size() >= kMostKept) others_.clear();
  const Glyph &kept = others_[key] = made;
  return kept.w > 0 ? &kept : nullptr;
}

std::vector<std::string> fixed_width_fonts() {
  std::vector<std::string> out;
  const Pattern pattern(FcPatternCreate());
  const std::unique_ptr<FcObjectSet, Freed<FcObjectSet, FcObjectSetDestroy>> what(
      FcObjectSetBuild(FC_FAMILY, FC_SPACING, nullptr));
  if (!pattern || !what) return out;
  const FontSet all(FcFontList(nullptr, pattern.get(), what.get()));
  for (int i = 0; all && i < all->nfont; ++i) {
    int spacing = FC_PROPORTIONAL;
    FcChar8 *family = nullptr;
    if (FcPatternGetInteger(all->fonts[i], FC_SPACING, 0, &spacing) != FcResultMatch || spacing < FC_DUAL) continue;
    if (FcPatternGetString(all->fonts[i], FC_FAMILY, 0, &family) != FcResultMatch) continue;
    out.emplace_back(reinterpret_cast<const char *>(family));
  }
  std::ranges::sort(out);
  const auto same = std::ranges::unique(out);
  out.erase(same.begin(), same.end());
  return out;
}

}  // namespace nexo
