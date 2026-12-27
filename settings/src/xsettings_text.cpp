// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <bit>
#include <concepts>

#include "xsettings.hpp"

namespace nde {

namespace {

template <std::unsigned_integral T>
void put(std::string &out, T value) {
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    const std::size_t byte = std::endian::native == std::endian::little ? i : sizeof(T) - 1 - i;
    out += static_cast<char>(value >> (8 * byte) & 0xFF);
  }
}

void fill(std::string &out) {
  constexpr std::size_t kUnit = 4;
  while (out.size() % kUnit != 0) out += '\0';
}

}  // namespace

std::string xsettings_text(const std::map<std::string, std::string> &values, std::uint32_t serial) {
  constexpr char kLeastFirst = 0, kMostFirst = 1, kText = 1;  // as the specification has them
  std::string out(1, std::endian::native == std::endian::little ? kLeastFirst : kMostFirst);
  fill(out);
  put(out, serial);
  put(out, static_cast<std::uint32_t>(values.size()));
  for (const auto &[name, value] : values) {
    out += kText;
    out += '\0';
    put(out, static_cast<std::uint16_t>(name.size()));  // names are ours, and short
    out += name;
    fill(out);
    put(out, serial);
    put(out, static_cast<std::uint32_t>(value.size()));
    out += value;
    fill(out);
  }
  return out;
}

}  // namespace nde
