// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is to be seen, as rectangles: colours, and letters out of the font's
// atlas. Drawn by OpenGL or without it.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "font.hpp"
#include "vt/terminal.hpp"

namespace nexo {

struct Quad {
  enum Kind : std::uint32_t { Plain, Letter, Image };
  std::int16_t x = 0, y = 0, w = 0, h = 0;
  std::int16_t from_x = 0, from_y = 0, pad = 0, pad2 = 0;
  std::uint32_t colour = 0;  // 0xAARRGGBB
  std::uint32_t kind = Plain;
};
static_assert(sizeof(Quad) == 24);  // the shader reads it so

// A part of an image, in pixels.
struct Placed {
  vt::ImagePtr image;
  double from_x = 0, from_y = 0, from_width = 0, from_height = 0;
  double x = 0, y = 0, width = 0, height = 0;
};

// To be drawn in this order: the image behind everything, quads up to
// `letters`, images up to `over`, quads up to `top`, and the rest of both.
struct Picture {
  std::optional<Placed> behind;
  std::vector<Quad> quads;
  std::vector<Placed> images;
  std::size_t letters = 0, top = 0, over = 0;
  bool blinks = false;  // it has text that blinks
};

struct Selection {
  vt::Place from, to;  // in any order; both belong to it
  bool block = false;
};

struct Look {
  int width = 0, height = 0;  // pixels
  int margin = 0;
  bool focused = false, cursor_on = true;  // `cursor_on`: not in the dark half of blinking
  bool blinking_on = true;                 // the same for text
  bool ligatures = false, bright_bold = false;
  bool aside = false;                      // the keyboard is in another terminal of the window
  double opacity = 1, flash = 0;           // of the ground; of a flash over everything
  vt::ImagePtr behind{};
  vt::CursorForm shape = vt::CursorForm::Block;
  std::optional<Selection> selection{};
  std::optional<std::pair<vt::Place, vt::Place>> link{};  // underlined
  std::uint32_t selected = 0;                           // the colour under a selection
  std::optional<std::uint32_t> selected_text{}, cursor_text{}, bold_text{};
  int scrolled = 0;
  double bar = 0;  // how much of the scroll bar is to be seen
  int bar_width = 0;
};

// Where the handle of the scroll bar is; no height if there is nothing to scroll.
struct Handle {
  int y = 0, h = 0;
};
Handle scroll_handle(const Look &look, int history, int rows);

// `out` is filled anew.
void make_picture(const vt::Frame &frame, const vt::Palette &palette, const Look &look, Font &font,
                  Picture &out);

}  // namespace nexo
