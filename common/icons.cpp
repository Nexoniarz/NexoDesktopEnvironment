// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "icons.hpp"

#include <NTK/N_Icon.H>
#include <NTK/N_Image_Surface.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/n_draw.H>

#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace nde {

N_Image *find_icon(const std::string &name, int size) {
  if (name.empty()) return nullptr;
  if (name[0] != '/') return N_Icon::get(name.c_str(), size);

  static std::map<std::pair<std::string, int>, std::unique_ptr<N_Image>> files;
  const auto [it, is_new] = files.try_emplace({name, size});
  if (is_new)
    if (N_Shared_Image *file = N_Shared_Image::get(name.c_str())) {
      // A copy, as each size has a scale of its own.
      if (file->w() > 0 && file->h() > 0) {
        it->second.reset(file->copy());
        it->second->scale(size, size, 1, 1);
      }
      file->release();
    }
  return it->second.get();
}

N_Image *generic_icon(int size) { return N_Icon::get("application-x-executable", size); }

Hue icon_hue(const std::string &name, const std::string &id) {
  constexpr int kSide = 32;
  static std::map<std::string, Hue> known;
  const auto [it, is_new] = known.try_emplace(name, Hue::Plain);
  if (is_new)
    if (N_Image *icon = find_icon(name, kSide)) {
      // Drawn, as a picture may keep its pixels in any way, or none at all.
      N_Image_Surface surface(kSide, kSide);
      N_Surface_Device::push_current(&surface);
      n_rectf(0, 0, kSide, kSide, NTK_WHITE);
      icon->draw(0, 0);
      N_Surface_Device::pop_current();
      const std::unique_ptr<N_RGB_Image> drawn(surface.image());
      if (drawn && drawn->array && drawn->d() >= 3 && drawn->data_h() > 0) {
        const auto depth = static_cast<std::size_t>(drawn->d());
        const auto row = static_cast<std::size_t>(drawn->data_w()) * depth;
        const auto step = drawn->ld() ? static_cast<std::size_t>(drawn->ld()) : row;
        std::vector<unsigned char> pixels;
        for (int y = 0; y < drawn->data_h(); ++y) {
          const unsigned char *from = drawn->array + static_cast<std::size_t>(y) * step;
          pixels.insert(pixels.end(), from, from + row);
        }
        it->second = main_hue(pixels, depth);
      }
    }
  return it->second == Hue::Plain ? hue_for_name(id) : it->second;
}

N_Image *first_icon(std::initializer_list<const char *> names, int size, unsigned colour) {
  for (const char *name : names)
    if (N_Image *icon = N_Icon::get(name, size, colour)) return icon;
  return nullptr;
}

}  // namespace nde
