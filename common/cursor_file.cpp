// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "cursor_file.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <istream>
#include <string_view>
#include <system_error>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

// From Xcursor(3): all numbers have 32 bits, the lowest byte first.
constexpr std::uint32_t kPictureType = 0xFFFD0002U;
constexpr std::size_t kHeader = 16, kEntry = 12, kPictureHeader = 36, kPoint = 4;
constexpr std::uint32_t kMostEntries = 4096;
constexpr std::uint32_t kMostSide = 512;

std::optional<std::uint32_t> number(std::string_view bytes, std::size_t at) {
  if (at > bytes.size() || bytes.size() - at < 4) return std::nullopt;
  std::uint32_t out = 0;
  for (std::size_t i = 4; i-- > 0;) out = out << 8 | static_cast<unsigned char>(bytes[at + i]);
  return out;
}

// Only what is needed: a file has every size and all pictures of an animation, often megabytes.
std::string piece(std::istream &in, std::size_t from, std::size_t length) {
  std::string out(length, '\0');
  in.clear();  // the piece before may have been cut off
  if (!in.seekg(static_cast<std::streamoff>(from))) return {};
  in.read(out.data(), static_cast<std::streamsize>(length));
  out.resize(static_cast<std::size_t>(in.gcount()));
  return out;
}

}  // namespace

std::optional<CursorPicture> read_cursor(std::istream &in, int size) {
  const std::string start = piece(in, 0, kHeader);
  if (!start.starts_with("Xcur")) return std::nullopt;
  const std::uint32_t header = number(start, 4).value_or(0), entries = std::min(number(start, 12).value_or(0), kMostEntries);
  if (header < kHeader) return std::nullopt;
  const std::string table = piece(in, header, entries * kEntry);
  long best = -1;
  std::size_t place = 0;
  for (std::size_t at = 0; at < entries * kEntry; at += kEntry) {
    const auto type = number(table, at), nominal = number(table, at + 4), position = number(table, at + 8);
    if (!type || !nominal || !position) break;  // it says that it has more than it has
    if (*type != kPictureType) continue;
    const long off = std::labs(static_cast<long>(std::min(*nominal, kMostSide * 4)) - size);
    if (best >= 0 && off >= best) continue;
    best = off;
    place = *position;
  }
  if (best < 0) return std::nullopt;
  const std::string picture = piece(in, place, kPictureHeader);
  const auto type = number(picture, 4), width = number(picture, 16), height = number(picture, 20);
  if (!type || *type != kPictureType || !width || !height || *width == 0 || *height == 0 || *width > kMostSide || *height > kMostSide)
    return std::nullopt;
  const std::size_t count = std::size_t{*width} * *height;
  const std::string points = piece(in, place + kPictureHeader, count * kPoint);
  if (points.size() != count * kPoint) return std::nullopt;
  CursorPicture out{static_cast<int>(*width), static_cast<int>(*height), std::vector<std::uint32_t>(count)};
  for (std::size_t i = 0; i < count; ++i) out.argb[i] = *number(points, kPoint * i);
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
    if (!fs::is_regular_file(file, error)) continue;
    std::ifstream in(file, std::ios::binary);
    if (auto picture = read_cursor(in, size)) return picture;
  }
  return std::nullopt;
}

}  // namespace nde
