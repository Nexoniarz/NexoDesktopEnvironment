// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A window that tells about a disk: how large and how full it is, and what is on it.
#pragma once

#include <string>

#include "drives.hpp"

namespace nde {

// For an id of Drives::all(), or without one for what is mounted at `place`, such as "/".
// `program` is the name for the window manager.
void show_drive_info(const Drives &drives, const std::string &id, const std::string &place, const char *program);

}  // namespace nde
