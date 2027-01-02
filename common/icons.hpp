// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <NTK/N_RGB_Image.H>

#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "colours.hpp"

class N_Image;

namespace nde {

// The picture a .desktop file names: from the user's icon theme, or a file.
// nullptr if there is none. It is kept for the next time; don't delete it.
N_Image *find_icon(const std::string &name, int size);

// The first of these symbols that the icon theme has; colour 0 is that of text.
N_Image *first_icon(std::initializer_list<const char *> names, int size, unsigned colour = 0);
N_Image *first_icon(const std::vector<const char *> &names, int size, unsigned colour = 0);

// What stands for a program without a picture.
N_Image *generic_icon(int size);

// Gives the windows of this program the picture of its .desktop file, for title
// bars and lists of windows. To be called before the first of them is made.
void set_program_icon(const std::string &name);

// The icon as pixels with their opacity, for those who need them. nullptr if there is none.
std::unique_ptr<N_RGB_Image> icon_picture(const std::string &name, int side);

// The colour a tile gets for this picture.
Hue icon_hue(const std::string &name, const std::string &id);

}  // namespace nde
