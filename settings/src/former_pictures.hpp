// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pictures that the user had before, to have one of them again.
#pragma once

#include <filesystem>
#include <vector>

namespace nexo {

// Keeps a copy of a picture before another one takes its place. The same one is kept only
// once, and comes first then. False if there was one and it couldn't be kept.
bool keep_picture(const std::filesystem::path &picture);

// The newest one first.
std::vector<std::filesystem::path> former_pictures();

}  // namespace nexo
