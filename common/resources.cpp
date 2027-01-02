// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "resources.hpp"

#include <charconv>
#include <string_view>

namespace nde {

namespace {

// Where its line starts, or npos.
std::size_t find_line(std::string_view text, std::string_view name) {
  for (std::size_t at = 0; at < text.size();) {
    const std::string_view line = text.substr(at, text.find('\n', at) - at);
    if (line.starts_with(name) && line.size() > name.size() && line[name.size()] == ':') return at;
    at += line.size() + 1;
  }
  return std::string_view::npos;
}

}  // namespace

std::optional<std::string> resource(const std::string &text, const std::string &name) {
  const std::size_t at = find_line(text, name);
  if (at == std::string::npos) return std::nullopt;
  std::string line = text.substr(at, text.find('\n', at) - at).substr(name.size() + 1);
  const std::size_t start = line.find_first_not_of(" \t");
  return start == std::string::npos ? std::string() : line.substr(start);
}

std::string with_resource(const std::string &text, const std::string &name, const std::optional<std::string> &value) {
  std::string out = text;
  if (const std::size_t at = find_line(text, name); at != std::string::npos) {
    const std::size_t end = text.find('\n', at);
    out.erase(at, end == std::string::npos ? end : end + 1 - at);
  }
  if (!value) return out;
  if (!out.empty() && out.back() != '\n') out += '\n';
  return out + name + ":\t" + *value + "\n";
}

namespace {

constexpr const char *kDots = "Xft.dpi";
constexpr int kUsualDots = 96, kWhole = 100;  // dots an inch, and percent
constexpr int kLeastScale = 25, kMostScale = 1000;

}  // namespace

int scale_of_resources(const std::string &text) {
  const std::string dots = resource(text, kDots).value_or("");
  int whole = 0;  // people write 96, or 96.0
  if (std::from_chars(dots.data(), dots.data() + dots.size(), whole).ec != std::errc()) return kWhole;
  if (whole < kUsualDots * kLeastScale / kWhole || whole > kUsualDots * kMostScale / kWhole) return kWhole;
  return (whole * kWhole + kUsualDots / 2) / kUsualDots;
}

std::string with_scale(const std::string &text, int percent) {
  return with_resource(text, kDots, std::to_string((percent * kUsualDots + kWhole / 2) / kWhole));
}

}  // namespace nde
