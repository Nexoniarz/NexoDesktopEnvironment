// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Which pictures there are, and which way up they belong. Without the toolkit.
#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace nexo {

enum class Format { Unknown, Png, Jpeg, Gif, Bmp, Svg, Webp, Avif, Tiff, Netpbm, Qoi, Ico, Xpm };
Format format_by_name(const std::filesystem::path &file);
bool is_picture(const std::filesystem::path &file);  // the same
std::vector<std::string_view> endings();  // of their names, such as ".png"
// By how the file starts, as a wrong ending is common. SVG is only text: it counts when the name says so.
Format format_of(std::span<const unsigned char> start, const std::filesystem::path &file);

// "photo 2" comes before "photo 10"; capital letters make no difference.
bool comes_before(std::string_view a, std::string_view b);

// The pictures in this folder, in this order.
std::vector<std::filesystem::path> pictures_beside(const std::filesystem::path &folder);
// How many there are, without looking further into very large folders.
std::size_t count_pictures(const std::filesystem::path &folder);
// So many further, around the ends; `current` may be gone meanwhile. Empty if there are none.
std::filesystem::path neighbour(const std::vector<std::filesystem::path> &all, const std::filesystem::path &current, int step);

// First mirrored (left becomes right), then turned to the right by quarters.
struct Turn {
  bool mirrored = false;
  int quarters = 0;
  bool operator==(const Turn &) const = default;
};
// As the camera says in the first bytes of a JPEG file (EXIF); nothing for anything else.
Turn camera_turn(std::span<const unsigned char> start);
// The same from such a block alone, as other kinds of files have it.
Turn exif_turn(std::span<const unsigned char> block);
// Where the point of a w x h picture goes.
struct Point {
  int x = 0, y = 0;
  bool operator==(const Point &) const = default;
};
Point turned(Point p, int w, int h, Turn turn);

}  // namespace nexo
