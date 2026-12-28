// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "cursor_file.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

// From Xcursor(3): all numbers have 32 bits, the lowest byte first.
constexpr std::uint32_t kPictureType = 0xFFFD0002U;
constexpr std::size_t kHeader = 16, kEntry = 12, kPictureHeader = 36;
constexpr std::uint32_t kMostSide = 512;
constexpr std::uintmax_t kMostBytes = 32U << 20;

std::optional<std::uint32_t> number(std::string_view bytes, std::size_t at) {
  if (at > bytes.size() || bytes.size() - at < 4) return std::nullopt;
  std::uint32_t out = 0;
  for (std::size_t i = 4; i-- > 0;) out = out << 8 | static_cast<unsigned char>(bytes[at + i]);
  return out;
}

}  // namespace

std::optional<CursorPicture> read_cursor(std::string_view bytes, int size) {
  if (!bytes.starts_with("Xcur")) return std::nullopt;
  const std::uint32_t header = number(bytes, 4).value_or(0), entries = number(bytes, 12).value_or(0);
  if (header < kHeader) return std::nullopt;
  long best = -1;
  std::size_t place = 0;
  for (std::uint32_t i = 0; i < entries; ++i) {
    const std::size_t at = header + std::size_t{i} * kEntry;
    const auto type = number(bytes, at), nominal = number(bytes, at + 4), position = number(bytes, at + 8);
    if (!type || !nominal || !position) break;  // it says that it has more than it has
    if (*type != kPictureType) continue;
    const long off = std::labs(static_cast<long>(std::min(*nominal, kMostSide * 4)) - size);
    if (best >= 0 && off >= best) continue;
    best = off;
    place = *position;
  }
  if (best < 0) return std::nullopt;
  const auto type = number(bytes, place + 4), width = number(bytes, place + 16), height = number(bytes, place + 20);
  if (!type || *type != kPictureType || !width || !height || *width == 0 || *height == 0 || *width > kMostSide || *height > kMostSide)
    return std::nullopt;
  const std::size_t count = std::size_t{*width} * *height, from = place + kPictureHeader;
  if (from > bytes.size() || (bytes.size() - from) / 4 < count) return std::nullopt;
  CursorPicture out{static_cast<int>(*width), static_cast<int>(*height), std::vector<std::uint32_t>(count)};
  for (std::size_t i = 0; i < count; ++i) out.argb[i] = *number(bytes, from + 4 * i);
  return out;
}

std::vector<CursorTheme> cursor_themes(const std::vector<fs::path> &folders) {
  std::vector<CursorTheme> out;
  for (const fs::path &folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error)) {
      const fs::path cursors = it->path() / "cursors";
      std::error_code none;
      if (!fs::exists(cursors / "left_ptr", none) && !fs::exists(cursors / "default", none)) continue;
      const std::string id = it->path().filename().string();
      // "default" only leads to another one; and the first place wins, as for programs.
      if (id == "default" || std::ranges::find(out, id, &CursorTheme::id) != out.end()) continue;
      CursorTheme theme{id, id, it->path()};
      read_lines(it->path() / "index.theme", [&theme](std::string_view key, const std::string &value) {
        if (key == "Name" && !value.empty()) theme.name = value;
      });
      out.push_back(std::move(theme));
    }
  }
  std::ranges::sort(out, {}, &CursorTheme::name);
  return out;
}

std::optional<CursorPicture> theme_cursor(const CursorTheme &theme, const std::vector<std::string> &names, int size) {
  for (const std::string &name : names) {
    const fs::path file = theme.folder / "cursors" / name;
    std::error_code error;
    if (!fs::is_regular_file(file, error) || fs::file_size(file, error) > kMostBytes || error) continue;
    std::ifstream in(file, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (auto picture = read_cursor(bytes, size)) return picture;
  }
  return std::nullopt;
}

}  // namespace nde
