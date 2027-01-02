// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The simple ones, which need no library.
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "decoders.hpp"

namespace nexo {

Points make_points(std::uint64_t w, std::uint64_t h) {
  constexpr std::uint64_t kLongest = kLongestSide;
  if (w == 0 || h == 0 || w > kLongest || h > kLongest || w * h > kMostBytes / Points::kDepth) return {};
  Points p;
  p.w = static_cast<int>(w);
  p.h = static_cast<int>(h);
  p.rgba = std::make_unique<std::uint8_t[]>(static_cast<std::size_t>(w * h) * Points::kDepth);  // zeroed
  return p;
}

double shown_for(double seconds) {
  constexpr double kShortest = 0.011, kUsual = 0.1, kLongest = 3600;
  return seconds < kShortest ? kUsual : std::min(seconds, kLongest);
}

namespace {

constexpr std::uint8_t kFull = 255;

Decoded one(Points points) {
  Decoded d;
  if (points.rgba) d.frames.push_back(std::move(points));
  return d;
}

// The words and numbers of a Netpbm file.
class Words {
 public:
  explicit Words(Bytes bytes) : bytes_(bytes) {}

  std::string next() {
    skip();
    std::string word;
    constexpr std::size_t kLongest = 32;
    while (at_ < bytes_.size() && !is_space(bytes_[at_]) && word.size() < kLongest) word += static_cast<char>(bytes_[at_++]);
    return word;
  }
  std::optional<std::uint32_t> number() {
    skip();
    if (at_ == bytes_.size() || !is_digit(bytes_[at_])) return std::nullopt;
    std::uint32_t value = 0;
    constexpr std::uint32_t kMost = 1'000'000;
    while (at_ < bytes_.size() && is_digit(bytes_[at_])) value = std::min(value * 10 + (bytes_[at_++] - '0'), kMost);
    return value;
  }
  // PBM may have them without spaces.
  std::optional<bool> bit() {
    skip();
    if (at_ == bytes_.size() || (bytes_[at_] != '0' && bytes_[at_] != '1')) return std::nullopt;
    return bytes_[at_++] == '1';
  }
  void end_line() {
    while (at_ < bytes_.size() && bytes_[at_++] != '\n') {}
  }
  Bytes after_space() const { return bytes_.subspan(std::min(at_ + 1, bytes_.size())); }
  Bytes rest() const { return bytes_.subspan(at_); }

 private:
  static bool is_space(unsigned char ch) { return ch == ' ' || (ch >= '\t' && ch <= '\r'); }
  static bool is_digit(unsigned char ch) { return ch >= '0' && ch <= '9'; }
  void skip() {
    while (at_ < bytes_.size() && (is_space(bytes_[at_]) || bytes_[at_] == '#')) {
      if (bytes_[at_] == '#') end_line();
      else ++at_;
    }
  }
  Bytes bytes_;
  std::size_t at_ = 0;
};

struct Netpbm {
  std::uint32_t w = 0, h = 0, depth = 0, most = 0;
};

void put(std::uint8_t *to, const std::array<std::uint32_t, 4> &from, const Netpbm &n) {
  const auto scaled = [&n](std::uint32_t value) {
    return static_cast<std::uint8_t>((std::min(value, n.most) * kFull + n.most / 2) / n.most);
  };
  const bool grey = n.depth < 3;
  for (std::size_t i = 0; i < 3; ++i) to[i] = scaled(from[grey ? 0 : i]);
  to[3] = n.depth == 2 ? scaled(from[1]) : n.depth == 4 ? scaled(from[3]) : kFull;
}

// What is missing at the end stays see-through.
Points read_values(const Netpbm &n, auto &&next) {
  constexpr std::uint32_t kMost = 65535;
  if (n.depth < 1 || n.depth > 4 || n.most < 1 || n.most > kMost) return {};
  Points p = make_points(n.w, n.h);
  const std::size_t count = p.rgba ? std::size_t{n.w} * n.h : 0;
  for (std::size_t i = 0; i < count; ++i) {
    std::array<std::uint32_t, 4> values{};
    for (std::size_t j = 0; j < n.depth; ++j) {
      const std::optional<std::uint32_t> value = next();
      if (!value) return i > 0 ? std::move(p) : Points{};
      values[j] = *value;
    }
    put(&p.rgba[i * Points::kDepth], values, n);
  }
  return p;
}

Points read_binary(const Netpbm &n, Bytes bytes) {
  std::size_t at = 0;
  const std::size_t width = n.most > kFull ? 2 : 1;
  return read_values(n, [&]() -> std::optional<std::uint32_t> {
    if (bytes.size() - at < width) return std::nullopt;
    const std::uint32_t value = width == 2 ? std::uint32_t{bytes[at]} << 8 | bytes[at + 1] : bytes[at];
    at += width;
    return value;
  });
}

// Eight points in a byte, and each line begins with a new one; 1 is black.
Points read_bits(std::uint32_t w, std::uint32_t h, Bytes bytes) {
  Points p = make_points(w, h);
  if (!p.rgba) return p;
  const std::size_t row = (std::size_t{w} + 7) / 8;
  for (std::size_t y = 0; y < h; ++y)
    for (std::size_t x = 0; x < w; ++x) {
      const std::size_t at = y * row + x / 8;
      if (at >= bytes.size()) return at > 0 ? std::move(p) : Points{};
      const bool black = (bytes[at] >> (7 - x % 8) & 1) != 0;
      std::uint8_t *to = &p.rgba[(y * w + x) * Points::kDepth];
      std::fill_n(to, 3, black ? std::uint8_t{0} : kFull);
      to[3] = kFull;
    }
  return p;
}

Points read_pam(Words &words) {
  Netpbm n;
  constexpr int kMostLines = 64;
  for (int i = 0; i < kMostLines; ++i) {
    const std::string name = words.next();
    if (name.empty()) return {};
    if (name == "ENDHDR") {
      words.end_line();
      return read_binary(n, words.rest());
    }
    std::uint32_t *value = name == "WIDTH" ? &n.w : name == "HEIGHT" ? &n.h : name == "DEPTH" ? &n.depth : name == "MAXVAL" ? &n.most : nullptr;
    if (value) *value = words.number().value_or(0);
    else words.end_line();  // the kind of tuples follows from their size
  }
  return {};
}

}  // namespace

Decoded decode_netpbm(Bytes file) {
  if (file.size() < 3 || file[0] != 'P') return {};
  const char kind = static_cast<char>(file[1]);
  Words words(file.subspan(2));
  if (kind == '7') return one(read_pam(words));
  if (kind < '1' || kind > '6') return {};
  Netpbm n;
  n.w = words.number().value_or(0);
  n.h = words.number().value_or(0);
  const bool bits = kind == '1' || kind == '4';
  n.most = bits ? 1 : words.number().value_or(0);
  n.depth = kind == '3' || kind == '6' ? 3 : 1;
  switch (kind) {
    case '1':
      return one(read_values(n, [&words]() -> std::optional<std::uint32_t> {
        const auto bit = words.bit();
        return bit ? std::optional<std::uint32_t>(*bit ? 0 : 1) : std::nullopt;
      }));
    case '2': case '3': return one(read_values(n, [&words] { return words.number(); }));
    case '4': return one(read_bits(n.w, n.h, words.after_space()));
    default: return one(read_binary(n, words.after_space()));
  }
}

// The Quite OK Image Format, https://qoiformat.org/qoi-specification.pdf
Decoded decode_qoi(Bytes file) {
  constexpr std::size_t kHead = 14;
  constexpr std::string_view kMagic = "qoif";
  if (file.size() < kHead || !std::equal(kMagic.begin(), kMagic.end(), file.begin())) return {};
  const auto number = [&file](std::size_t at) {
    return std::uint32_t{file[at]} << 24 | std::uint32_t{file[at + 1]} << 16 | std::uint32_t{file[at + 2]} << 8 | file[at + 3];
  };
  Points p = make_points(number(4), number(8));
  if (!p.rgba) return {};

  using Point4 = std::array<std::uint8_t, 4>;
  std::array<Point4, 64> seen{};
  Point4 now{0, 0, 0, kFull};
  std::size_t at = kHead;
  unsigned run = 0;
  const std::size_t count = static_cast<std::size_t>(p.w) * static_cast<std::size_t>(p.h);
  const auto has = [&](std::size_t bytes) { return file.size() - at >= bytes; };
  const auto add = [](std::uint8_t value, int by) { return static_cast<std::uint8_t>(value + by); };  // around the ends
  for (std::size_t i = 0; i < count; ++i) {
    if (run > 0) {
      --run;
    } else {
      if (!has(1)) break;
      const unsigned tag = file[at++];
      constexpr unsigned kRgb = 0xFE, kRgba = 0xFF, kLow = 0x3F;
      if (tag == kRgb || tag == kRgba) {
        const std::size_t length = tag == kRgb ? 3 : 4;
        if (!has(length)) break;
        std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(at), length, now.begin());
        at += length;
      } else if (tag >> 6 == 0) {
        now = seen[tag];
      } else if (tag >> 6 == 1) {
        now = {add(now[0], static_cast<int>(tag >> 4 & 3) - 2), add(now[1], static_cast<int>(tag >> 2 & 3) - 2),
               add(now[2], static_cast<int>(tag & 3) - 2), now[3]};
      } else if (tag >> 6 == 2) {
        if (!has(1)) break;
        const int green = static_cast<int>(tag & kLow) - 32, more = file[at++];
        now = {add(now[0], green - 8 + (more >> 4)), add(now[1], green), add(now[2], green - 8 + (more & 15)), now[3]};
      } else {
        run = tag & kLow;
      }
      seen[(now[0] * 3U + now[1] * 5U + now[2] * 7U + now[3] * 11U) % seen.size()] = now;
    }
    std::ranges::copy(now, &p.rgba[i * Points::kDepth]);
  }
  return one(std::move(p));
}

std::size_t count_gif_frames(Bytes file) {
  constexpr std::size_t kHead = 13, kPlace = 10;
  constexpr unsigned kHasColours = 0x80, kExtension = 0x21, kPicture = 0x2C;
  if (file.size() < kHead) return 0;
  const auto colours = [](unsigned flags) { return flags & kHasColours ? std::size_t{3} << ((flags & 7) + 1) : 0; };
  std::size_t at = kHead + colours(file[10]), count = 0;
  while (at < file.size()) {
    const unsigned kind = file[at];
    if (kind == kExtension) {
      at += 2;
    } else if (kind == kPicture && file.size() - at > kPlace) {
      ++count;
      at += kPlace + colours(file[at + 9]) + 1;  // and the size of its codes
    } else {
      break;
    }
    // Pieces, each with its length before it; one without any is the end.
    while (at < file.size() && file[at] != 0) at += std::size_t{file[at]} + 1;
    ++at;
  }
  return count;
}

}  // namespace nexo
