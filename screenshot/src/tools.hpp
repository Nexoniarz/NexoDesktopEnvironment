// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What one draws with, and the keys that choose it.
#pragma once

#include <NTK/N_Button.H>

#include <array>
#include <cstdint>
#include <functional>

namespace nde {

enum class Tool { Select, Pen, Marker, Line, Arrow, Box, Ellipse, Text, Number, Pixels };
constexpr int kTools = 10;

constexpr std::array<std::uint32_t, 8> kColours{0xE5383B, 0xF77F00, 0xFFD60A, 0x2DC653, 0x1D8CF0, 0x8B5CF6, 0xFFFFFF, 0x000000};
constexpr std::array<int, 3> kWidths{3, 6, 12};         // pixels of the picture
constexpr std::array<int, 3> kLetterSizes{18, 28, 44};  // that go with them

const char *tool_name(Tool tool);

// Its picture is drawn here, so it looks the same with every icon theme.
class ToolKey : public N_Button {
 public:
  ToolKey(Tool tool, std::function<void()> press);
  void choose(bool chosen);

 protected:
  void draw() override;

 private:
  Tool tool_;
};

class ColourKey : public N_Button {
 public:
  ColourKey(std::uint32_t rgb, std::function<void()> press);
  void choose(bool chosen);

 protected:
  void draw() override;

 private:
  std::uint32_t rgb_;
  bool chosen_ = false;
};

class WidthKey : public N_Button {
 public:
  WidthKey(int width, std::function<void()> press);
  void choose(bool chosen);

 protected:
  void draw() override;

 private:
  int width_;
};

}  // namespace nde
