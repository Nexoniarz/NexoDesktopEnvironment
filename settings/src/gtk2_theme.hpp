// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// ReliefUI for GTK 2, which knows no style sheets: its own "pixmap" engine
// stretches small pictures over the parts, and we draw those.
#pragma once

#include <NTK/N_Relief.H>

#include <array>
#include <filesystem>

namespace nde {

using Roles = std::array<unsigned, RELIEF_ROLE_COUNT>;  // the colours of the look

// The file gtkrc and its pictures, in this folder.
bool write_gtk2_theme(const std::filesystem::path &folder, const Roles &roles);

}  // namespace nde
