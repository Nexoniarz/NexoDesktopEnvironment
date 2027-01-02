// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "picture_size.hpp"

#include <fstream>
#include <iterator>
#include <string>

namespace nde {

namespace {

// Big-endian, `count` bytes; the caller has checked that they are there.
unsigned number(std::string_view bytes, std::size_t at, int count) {
  unsigned out = 0;
  for (int i = 0; i < count; ++i) out = out << 8 | static_cast<unsigned char>(bytes[at + static_cast<std::size_t>(i)]);
  return out;
}

}  // namespace

std::optional<std::pair<unsigned, unsigned>> picture_size(std::string_view bytes) {
  using namespace std::string_view_literals;
  constexpr std::size_t kPngHeader = 24;
  if (bytes.starts_with("\x89PNG\r\n\x1a\n"sv)) {
    if (bytes.size() < kPngHeader || bytes.substr(12, 4) != "IHDR") return std::nullopt;
    return std::pair{number(bytes, 16, 4), number(bytes, 20, 4)};
  }
  if (!bytes.starts_with("\xff\xd8"sv)) return std::nullopt;
  // JPEG: segments with a marker and a length, until the one with the frame.
  for (std::size_t at = 2; at + 9 <= bytes.size();) {
    if (static_cast<unsigned char>(bytes[at]) != 0xFF) return std::nullopt;
    const auto marker = static_cast<unsigned char>(bytes[at + 1]);
    if (marker == 0xFF) {  // they may be padded
      ++at;
      continue;
    }
    const bool frame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
    if (frame) return std::pair{number(bytes, at + 7, 2), number(bytes, at + 5, 2)};
    const unsigned length = number(bytes, at + 2, 2);
    if (length < 2) return std::nullopt;
    at += 2 + length;
  }
  return std::nullopt;
}

bool good_picture(const char *file) {
  std::ifstream in(file, std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(in), {}};
  constexpr unsigned kMostSide = 4096;
  const auto size = picture_size(bytes);
  return size && size->first > 0 && size->second > 0 && size->first <= kMostSide && size->second <= kMostSide;
}

}  // namespace nde
