// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// ReliefUI for GTK 2, which knows no style sheets: its own "pixmap" engine
// stretches small pictures over the parts, and we draw those.
#pragma once

#include <filesystem>

#include "gtk_shape.hpp"

namespace nde {


// The file gtkrc and its pictures, in this folder.
bool write_gtk2_theme(const std::filesystem::path &folder, const Roles &roles);

}  // namespace nde
