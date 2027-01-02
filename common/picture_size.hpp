// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How large a picture will be, before all of it is unpacked: a small file can
// be of a picture that fills the memory.
#pragma once

#include <optional>
#include <string_view>
#include <utility>

namespace nde {

// Width and height of a PNG or JPEG file; nullopt for anything else.
std::optional<std::pair<unsigned, unsigned>> picture_size(std::string_view bytes);

// Whether the file can be shown without harm: a larger one could take all the memory.
constexpr unsigned kLargestPortrait = 4096, kLargestWallpaper = 8192;  // of a side
bool good_picture(const char *file, unsigned largest = kLargestPortrait);

}  // namespace nde
