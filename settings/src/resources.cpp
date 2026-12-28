// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <string_view>

#include "cursors.hpp"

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

}  // namespace nde
