// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// ICC profiles of monitors: what a colourimeter found out about one, as a file.
// The programs that draw read most of it; here is its name, and the calibration
// that goes into the graphics card.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct ColourProfile {
  std::string name;
  std::array<std::vector<std::uint16_t>, 3> curves;  // red, green, blue; empty: nothing to calibrate
};

// nullopt if it isn't the profile of a monitor, or is damaged.
std::optional<ColourProfile> read_colour_profile(std::string_view bytes);

// The bytes of such a file; nullopt if there is none, or it is larger than any profile.
std::optional<std::string> load_colour_profile(const std::filesystem::path &file);

// The curve with another number of points.
std::vector<std::uint16_t> resampled(const std::vector<std::uint16_t> &curve, std::size_t size);

struct FoundProfile {
  std::filesystem::path file;
  std::string name;
};
// The monitors' profiles in the folders for them (ICC Profiles In X, colord), by name.
std::vector<FoundProfile> find_colour_profiles();

// Copies a profile into the user's folder for them. "" if it isn't one, or can't be written.
std::filesystem::path keep_colour_profile(const std::filesystem::path &file);

}  // namespace nde
