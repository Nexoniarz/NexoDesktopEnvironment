// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Palettes: colours for everything: ready ones, and the user's own. Each is a theme file of
// NTK with nothing but colours, so the shapes stay; GTK and Qt get them from there.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct ColourScheme {
  std::string name;
  // 0xRRGGBB each. Panels are cards, menus and the taskbar; fields are where data goes in.
  std::uint32_t window = 0, panel = 0, field = 0, key = 0, text = 0, accent = 0;
  bool operator==(const ColourScheme &) const = default;

  bool is_dark() const;
  bool readable() const;  // whether the text can be told from what is behind it
};

const std::vector<ColourScheme> &ready_schemes();

// The file's text, and back. Only for files that were made here.
std::string scheme_text(const ColourScheme &scheme);
std::optional<ColourScheme> read_scheme(std::string_view text);
// KDE's colour schemes (*.colors), which there are many of.
std::optional<ColourScheme> read_kde_scheme(std::string_view text);

// The id of its style. It has the colours in it: programs look again only for another id.
std::string scheme_id(const ColourScheme &scheme);
constexpr std::string_view kSchemePrefix = "colours-";
constexpr bool is_scheme_id(std::string_view id) { return id.starts_with(kSchemePrefix); }

struct SavedScheme {
  std::string id;
  ColourScheme scheme;
};
std::vector<SavedScheme> schemes_in(const std::filesystem::path &folder);  // by name
bool save_scheme(const std::filesystem::path &folder, const ColourScheme &scheme);
void remove_scheme(const std::filesystem::path &folder, const std::string &id);

std::string rgb_text(std::uint32_t rgb);  // "#1d8cf0"

}  // namespace nde
