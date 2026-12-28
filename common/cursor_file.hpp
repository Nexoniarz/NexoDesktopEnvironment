// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Pointer themes, and the pictures in them (files of Xcursor).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct CursorPicture {
  int width = 0, height = 0;
  std::vector<std::uint32_t> argb;  // premultiplied
};

// The picture made for a size near this one; the first of an animation.
// nullopt if this isn't such a file, or a broken one.
std::optional<CursorPicture> read_cursor(std::string_view bytes, int size);

struct CursorTheme {
  std::string id, name;  // its folder's name, and the one for people
  std::filesystem::path folder;
};
std::vector<CursorTheme> cursor_themes(const std::vector<std::filesystem::path> &folders);

// The first of these names that the theme has, such as "left_ptr" or "default".
std::optional<CursorPicture> theme_cursor(const CursorTheme &theme, const std::vector<std::string> &names, int size);

}  // namespace nde
