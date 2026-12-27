// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <string>

#include "colours.hpp"

class N_Image;

namespace nde {

// The picture a .desktop file names: from the user's icon theme, or a file.
// nullptr if there is none. It is kept for the next time; don't delete it.
N_Image *find_icon(const std::string &name, int size);

// What stands for a program without a picture.
N_Image *generic_icon(int size);

// The colour a tile gets for this picture.
Hue icon_hue(const std::string &name, const std::string &id);

}  // namespace nde
