// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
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

struct Selection {
  vt::Place from, to;  // in any order; both belong to it
  bool block = false;
};

struct Look {
  int width = 0, height = 0;  // pixels
  int margin = 0;
  bool focused = false, cursor_on = true;  // `cursor_on`: not in the dark half of blinking
  vt::CursorForm shape = vt::CursorForm::Block;
  std::optional<Selection> selection{};
  std::optional<std::pair<vt::Place, vt::Place>> link{};  // underlined
  std::uint32_t selected = 0;                           // the colour under a selection
  int scrolled = 0;
  double bar = 0;  // how much of the scroll bar is to be seen
  int bar_width = 0;
};

// Where the handle of the scroll bar is; no height if there is nothing to scroll.
struct Handle {
  int y = 0, h = 0;
};
Handle scroll_handle(const Look &look, int history, int rows);

// `quads` is filled anew.
void make_picture(const vt::Frame &frame, const vt::Palette &palette, const Look &look, Font &font,
                  std::vector<Quad> &quads);

}  // namespace nexo
