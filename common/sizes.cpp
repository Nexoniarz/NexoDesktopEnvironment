// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "sizes.hpp"

#include <clocale>
#include <array>
#include <cstddef>
#include <cstdio>

namespace nde {

std::string size_text(std::uint64_t bytes, bool thousands) {
  const double step = thousands ? 1000 : 1024;
  static constexpr std::array<const char *, 5> kBinary{"B", "KiB", "MiB", "GiB", "TiB"}, kDecimal{"B", "kB", "MB", "GB", "TB"};
  const auto &units = thousands ? kDecimal : kBinary;
  double value = static_cast<double>(bytes);
  std::size_t unit = 0;
  while (value >= step && unit + 1 < units.size()) {
    value /= step;
    ++unit;
  }
  std::array<char, 64> text{};
  std::snprintf(text.data(), text.size(), "%.*f %s", unit < 2 || value >= 100 ? 0 : 1, value, units[unit]);
  return text.data();
}

std::string grouped(std::uint64_t number) {
  constexpr std::size_t kGroup = 3;
  const std::lconv *locale = std::localeconv();
  const std::string between = locale && locale->thousands_sep ? locale->thousands_sep : "";
  std::string out = std::to_string(number);
  if (between.empty()) return out;
  for (std::size_t at = out.size(); at > kGroup;) out.insert(at -= kGroup, between);
  return out;
}

}  // namespace nde
