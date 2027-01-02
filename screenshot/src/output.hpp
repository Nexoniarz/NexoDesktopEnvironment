// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where pictures go: a file among the user's pictures, as PNG.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "shot.hpp"

namespace nde {

std::filesystem::path new_file();  // a name that is free; empty if there is no such folder
std::string png_of(const Shot &shot);  // empty if it didn't work
bool write_picture(const std::filesystem::path &file, const std::string &png);
Shot empty_picture();  // white, and as large as is usual for the web
std::optional<Shot> read_picture(const std::filesystem::path &file);  // of any kind that nexo-viewer shows

}  // namespace nde
