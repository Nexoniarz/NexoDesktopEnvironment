// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// ReliefUI, as themes of GTK 2, 3 and 4.
#pragma once

#include <filesystem>
#include <string>

namespace nde {

// Of the look in use. The name says which, so programs notice another one.
std::string gtk_theme_name(const std::string &theme, const std::string &accent, const std::string &shape);

// Writes it to this folder of themes, and removes the ones we made before.
bool write_gtk_theme(const std::filesystem::path &themes, const std::string &name);

// The colours alone: for programs with libadwaita, which know no themes, and to
// stand after those of the user, which would win over the theme's.
std::string gtk_colours();

}  // namespace nde
