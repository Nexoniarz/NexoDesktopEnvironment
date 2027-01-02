// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "icons.hpp"

#include <NTK/N_Icon.H>
#include <NTK/N_Image_Surface.H>
#include <NTK/N_SVG_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/N_Window.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "logos.hpp"

namespace nde {

namespace {

// The logo of one of our own programs: it is there without being installed, and in any theme.
N_Image *own_logo(const std::string &name, int size) {
  static std::map<std::pair<std::string, int>, std::unique_ptr<N_Image>> made;
  const auto it = std::ranges::find(kLogos, std::string_view(name), &Logo::name);
  if (it == kLogos.end()) return nullptr;
  std::unique_ptr<N_Image> &logo = made[{name, size}];
  if (!logo) {
    auto drawing = std::make_unique<N_SVG_Image>(nullptr, it->svg);
    if (drawing->fail()) return nullptr;
    drawing->scale(size, size, 1, 1);
    logo = std::move(drawing);
  }
  return logo.get();
}

}  // namespace

N_Image *find_icon(const std::string &name, int size) {
  if (name.empty()) return nullptr;
  if (name[0] != '/') {
    N_Image *const icon = N_Icon::get(name.c_str(), size);
    return icon ? icon : own_logo(name, size);
  }

  static std::map<std::pair<std::string, int>, std::unique_ptr<N_Image>> files;
  const auto [it, is_new] = files.try_emplace({name, size});
  if (is_new)
    if (N_Shared_Image *file = N_Shared_Image::get(name.c_str())) {
      // A copy, as each size has a scale of its own. That of the shared image itself would be the same one again.
      if (file->image() && file->w() > 0 && file->h() > 0) {
        it->second.reset(file->image()->copy());
        it->second->scale(size, size, 1, 1);
      }
      file->release();
    }
  // An entry may name a file of a version that is gone; the theme may have the program's icon.
  if (!it->second) return N_Icon::get(std::filesystem::path(name).stem().c_str(), size);
  return it->second.get();
}

N_Image *generic_icon(int size) { return N_Icon::get("application-x-executable", size); }

namespace {

std::unique_ptr<N_RGB_Image> drawn_on(N_Image &icon, int side, N_Color ground) {
  N_Image_Surface surface(side, side);
  N_Surface_Device::push_current(&surface);
  n_rectf(0, 0, side, side, ground);
  icon.draw(0, 0);
  N_Surface_Device::pop_current();
  return std::unique_ptr<N_RGB_Image>(surface.image());
}

// With its opacity, which a surface doesn't have: what is the same on black
// and on white covers them, what differs lets them through.
std::unique_ptr<N_RGB_Image> with_opacity(N_Image &icon, int side) {
  constexpr int kDepth = 4, kFull = 255;
  const auto dark = drawn_on(icon, side, NTK_BLACK), light = drawn_on(icon, side, NTK_WHITE);
  const auto whole = [side](const std::unique_ptr<N_RGB_Image> &i) {
    return i && i->array && i->d() >= 3 && i->data_w() == side && i->data_h() == side;
  };
  if (!whole(dark) || !whole(light) || dark->d() != light->d() || dark->ld() != light->ld()) return nullptr;
  const auto count = static_cast<std::size_t>(side), depth = static_cast<std::size_t>(dark->d());
  const std::size_t row = dark->ld() ? static_cast<std::size_t>(dark->ld()) : count * depth;
  auto pixels = std::make_unique<uchar[]>(count * count * kDepth);
  for (std::size_t y = 0; y < count; ++y)
    for (std::size_t x = 0; x < count; ++x) {
      const uchar *on_dark = dark->array + y * row + x * depth, *on_light = light->array + y * row + x * depth;
      uchar *out = pixels.get() + (y * count + x) * kDepth;
      const int opacity = std::clamp(kFull - (on_light[1] - on_dark[1]), 0, kFull);
      for (std::size_t c = 0; c < 3; ++c)
        out[c] = static_cast<uchar>(opacity == 0 ? 0 : std::min(on_dark[c] * kFull / opacity, kFull));
      out[3] = static_cast<uchar>(opacity);
    }
  auto image = std::make_unique<N_RGB_Image>(pixels.release(), side, side, kDepth);
  image->alloc_array = 1;  // it frees them
  return image;
}

}  // namespace

std::unique_ptr<N_RGB_Image> icon_picture(const std::string &name, int side) {
  N_Image *icon = find_icon(name, side);
  return icon ? with_opacity(*icon, side) : nullptr;
}

void set_program_icon(const std::string &name) {
  std::vector<std::unique_ptr<N_RGB_Image>> pictures;
  std::vector<const N_RGB_Image *> pointers;
  for (const int side : {24, 64})  // for title bars, and for lists of windows
    if (auto picture = icon_picture(name, side)) {
      pointers.push_back(picture.get());
      pictures.push_back(std::move(picture));
    }
  if (!pointers.empty()) N_Window::default_icons(pointers.data(), static_cast<int>(pointers.size()));  // it copies them
}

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

N_Image *first_icon(const std::vector<const char *> &names, int size, unsigned colour) {
  for (const char *name : names)
    if (N_Image *icon = first_icon({name}, size, colour)) return icon;
  return nullptr;
}

N_Image *first_icon(std::initializer_list<const char *> names, int size, unsigned colour) {
  for (const char *name : names)
    if (N_Image *icon = N_Icon::get(name, size, colour)) return icon;
  return nullptr;
}

}  // namespace nde
