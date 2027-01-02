// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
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

std::string xsettings_text(const XSettingsValues &values, std::uint32_t serial) {
  constexpr char kLeastFirst = 0, kMostFirst = 1, kNumber = 0, kText = 1;  // as the specification has them
  std::string out(1, std::endian::native == std::endian::little ? kLeastFirst : kMostFirst);
  fill(out);
  put(out, serial);
  put(out, static_cast<std::uint32_t>(values.size()));
  for (const auto &[name, value] : values) {
    const auto *text = std::get_if<std::string>(&value);
    out += text ? kText : kNumber;
    out += '\0';
    put(out, static_cast<std::uint16_t>(name.size()));  // names are ours, and short
    out += name;
    fill(out);
    put(out, serial);
    if (!text) {
      put(out, static_cast<std::uint32_t>(std::get<std::int32_t>(value)));
      continue;
    }
    put(out, static_cast<std::uint32_t>(text->size()));
    out += *text;
    fill(out);
  }
  return out;
}

}  // namespace nde
