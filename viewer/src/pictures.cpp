// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pictures.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::array<std::pair<std::string_view, Format>, 19> kEndings{{{".png", Format::Png}, {".jpg", Format::Jpeg},
    {".jpeg", Format::Jpeg}, {".jpe", Format::Jpeg}, {".gif", Format::Gif}, {".bmp", Format::Bmp}, {".svg", Format::Svg},
    {".webp", Format::Webp}, {".avif", Format::Avif}, {".tif", Format::Tiff}, {".tiff", Format::Tiff}, {".ppm", Format::Netpbm},
    {".pgm", Format::Netpbm}, {".pbm", Format::Netpbm}, {".pnm", Format::Netpbm}, {".pam", Format::Netpbm},
    {".qoi", Format::Qoi}, {".ico", Format::Ico}, {".xpm", Format::Xpm}}};

bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }
char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; }

std::string_view digits_at(std::string_view s, std::size_t at) {
  std::size_t end = at;
  while (end < s.size() && is_digit(s[end])) ++end;
  return s.substr(at, end - at);
}

std::string_view without_zeros(std::string_view digits) {
  digits.remove_prefix(std::min(digits.find_first_not_of('0'), digits.size()));
  return digits;
}

bool starts_with(std::span<const unsigned char> bytes, std::string_view what) {
  return bytes.size() >= what.size() &&
         std::equal(what.begin(), what.end(), bytes.begin(), [](char a, unsigned char b) { return static_cast<unsigned char>(a) == b; });
}

// The numbers of a TIFF block, in the byte order that it names. Nothing outside of it.
class Tiff {
 public:
  explicit Tiff(std::span<const unsigned char> bytes) : bytes_(bytes) {
    big_ = starts_with(bytes, "MM");
    known_ = big_ || starts_with(bytes, "II");
  }
  bool known() const { return known_; }
  std::optional<std::uint32_t> number(std::size_t at, std::size_t length) const {
    if (at > bytes_.size() || length > bytes_.size() - at) return std::nullopt;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < length; ++i) value = value << 8 | bytes_[at + (big_ ? i : length - 1 - i)];
    return value;
  }

 private:
  std::span<const unsigned char> bytes_;
  bool big_ = false, known_ = false;
};

Turn turn_in(std::span<const unsigned char> block) {
  const Tiff tiff(block);
  constexpr std::size_t kFirstList = 4, kEntry = 12, kValue = 8;
  constexpr std::uint32_t kOrientation = 0x0112;
  if (!tiff.known()) return {};
  const auto list = tiff.number(kFirstList, 4);
  const auto count = list ? tiff.number(*list, 2) : std::nullopt;
  for (std::uint32_t i = 0; count && i < *count; ++i) {
    const std::size_t entry = std::size_t{*list} + 2 + i * kEntry;
    const auto tag = tiff.number(entry, 2);
    if (!tag) return {};
    if (*tag != kOrientation) continue;
    // What EXIF calls 1 to 8.
    constexpr std::array<Turn, 9> kTurns{{{}, {}, {true, 0}, {false, 2}, {true, 2}, {true, 3}, {false, 1}, {true, 1}, {false, 3}}};
    const std::uint32_t value = tiff.number(entry + kValue, 2).value_or(0);
    return value < kTurns.size() ? kTurns[value] : Turn{};
  }
  return {};
}

}  // namespace

Format format_by_name(const fs::path &file) {
  std::string end = file.extension().string();
  std::ranges::transform(end, end.begin(), lower);
  const auto it = std::ranges::find(kEndings, std::string_view(end), [](const auto &e) { return e.first; });
  return it == kEndings.end() ? Format::Unknown : it->second;
}

std::vector<std::string_view> endings() {
  std::vector<std::string_view> out;
  for (const auto &[ending, format] : kEndings) out.push_back(ending);
  return out;
}

bool is_picture(const fs::path &file) { return format_by_name(file) != Format::Unknown; }

Format format_of(std::span<const unsigned char> start, const fs::path &file) {
  if (starts_with(start, "\x89PNG")) return Format::Png;
  if (starts_with(start, "\xFF\xD8\xFF")) return Format::Jpeg;
  if (starts_with(start, "GIF8")) return Format::Gif;
  if (starts_with(start, "BM")) return Format::Bmp;
  if (starts_with(start, "qoif")) return Format::Qoi;
  if (starts_with(start, "/* XPM")) return Format::Xpm;
  if (starts_with(start, std::string_view("II*\0", 4)) || starts_with(start, std::string_view("MM\0*", 4))) return Format::Tiff;
  if (starts_with(start, std::string_view("\0\0\1\0", 4))) return Format::Ico;
  constexpr std::size_t kKind = 8;  // in the containers of WebP and AVIF
  if (starts_with(start, "RIFF") && start.size() > kKind && starts_with(start.subspan(kKind), "WEBP")) return Format::Webp;
  if (start.size() > kKind && starts_with(start.subspan(4), "ftyp") && starts_with(start.subspan(kKind), "avi")) return Format::Avif;
  if (start.size() > 2 && start[0] == 'P' && start[1] >= '1' && start[1] <= '7' && (start[2] <= ' ' || start[2] == '#'))
    return Format::Netpbm;
  return format_by_name(file) == Format::Svg ? Format::Svg : Format::Unknown;
}

bool comes_before(std::string_view a, std::string_view b) {
  std::size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (is_digit(a[i]) && is_digit(b[j])) {
      const std::string_view all_a = digits_at(a, i), all_b = digits_at(b, j);
      const std::string_view x = without_zeros(all_a), y = without_zeros(all_b);
      if (x.size() != y.size()) return x.size() < y.size();
      if (x != y) return x < y;
      i += all_a.size();
      j += all_b.size();
      continue;
    }
    const auto x = static_cast<unsigned char>(lower(a[i++])), y = static_cast<unsigned char>(lower(b[j++]));
    if (x != y) return x < y;
  }
  if (i < a.size() || j < b.size()) return i == a.size();
  return a < b;  // "A" and "a", "01" and "1": always the same order
}

std::vector<fs::path> pictures_beside(const fs::path &folder) {
  std::vector<fs::path> all;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    std::error_code none;
    const std::string name = it->path().filename().string();
    if (!name.starts_with('.') && format_by_name(it->path()) != Format::Unknown && it->is_regular_file(none)) all.push_back(it->path());
  }
  std::ranges::sort(all, [](const fs::path &a, const fs::path &b) { return comes_before(a.filename().string(), b.filename().string()); });
  return all;
}

std::size_t count_pictures(const fs::path &folder) {
  constexpr int kMostFiles = 5000;
  std::size_t count = 0;
  std::error_code error;
  int files = 0;
  for (fs::directory_iterator it(folder, error), end; !error && it != end && files < kMostFiles; it.increment(error), ++files)
    if (is_picture(it->path()) && !it->path().filename().string().starts_with('.')) ++count;
  return count;
}

fs::path neighbour(const std::vector<fs::path> &all, const fs::path &current, int step) {
  if (all.empty()) return {};
  const auto count = static_cast<std::ptrdiff_t>(all.size());
  auto it = std::ranges::find(all, current);
  std::ptrdiff_t at = it - all.begin();
  if (it == all.end()) {  // from the place where it was
    it = std::ranges::find_if(all, [&](const fs::path &p) { return comes_before(current.filename().string(), p.filename().string()); });
    at = it - all.begin() - (step > 0 ? 1 : 0);
  }
  return all[static_cast<std::size_t>(((at + step) % count + count) % count)];
}

Turn exif_turn(std::span<const unsigned char> block) {
  constexpr std::string_view kExif("Exif\0\0", 6);  // some have it here too
  return turn_in(starts_with(block, kExif) ? block.subspan(kExif.size()) : block);
}

Turn camera_turn(std::span<const unsigned char> bytes) {
  if (!starts_with(bytes, "\xFF\xD8")) return {};
  constexpr unsigned kMark = 0xFF, kApp1 = 0xE1, kPicture = 0xDA;
  constexpr std::size_t kHead = 4;  // the mark, its kind, and the length, which counts itself
  constexpr std::string_view kExif("Exif\0\0", 6);
  for (std::size_t at = 2; bytes.size() >= at + kHead && bytes[at] == kMark && bytes[at + 1] != kPicture;) {
    const std::size_t length = std::size_t{bytes[at + 2]} << 8 | bytes[at + 3];
    if (length < 2) return {};
    const auto rest = bytes.subspan(at + kHead);
    const auto block = rest.first(std::min(rest.size(), length - 2));
    if (bytes[at + 1] == kApp1 && starts_with(block, kExif)) return turn_in(block.subspan(kExif.size()));
    at += 2 + length;
  }
  return {};
}

Point turned(Point p, int w, int h, Turn turn) {
  if (turn.mirrored) p.x = w - 1 - p.x;
  switch (turn.quarters % 4) {
    case 1: return {h - 1 - p.y, p.x};
    case 2: return {w - 1 - p.x, h - 1 - p.y};
    case 3: return {p.y, w - 1 - p.x};
    default: return p;
  }
}

}  // namespace nexo
