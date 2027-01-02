// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "soft_text.hpp"

#include <NTK/N_Image_Surface.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace nde {

namespace {

constexpr int kBlur = 2, kPasses = 3;        // three boxes come close to a Gaussian blur
constexpr int kSpare = kBlur * kPasses + 1;  // how far the shadow reaches
constexpr int kDown = 1;                     // light comes from above
constexpr int kStrength = 230;               // percent; thin letters blur to very little

// The mean of the neighbours, along a line of numbers that lie `step` apart.
void blur_line(unsigned char *line, int count, std::size_t step, std::vector<unsigned char> &copy) {
  copy.resize(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) copy[static_cast<std::size_t>(i)] = line[static_cast<std::size_t>(i) * step];
  const auto at = [&](int i) { return i < 0 || i >= count ? 0 : int{copy[static_cast<std::size_t>(i)]}; };
  int sum = 0;
  for (int i = -kBlur; i < kBlur; ++i) sum += at(i);
  for (int i = 0; i < count; ++i) {
    sum += at(i + kBlur);
    line[static_cast<std::size_t>(i) * step] = static_cast<unsigned char>(sum / (2 * kBlur + 1));
    sum -= at(i - kBlur);
  }
}

void draw_line(const std::string &text, int x, int y, int w, int h) {
  n_draw(text.c_str(), x, y, w, h, NTK_ALIGN_CENTER | NTK_ALIGN_CLIP, nullptr, 0);
}

}  // namespace

SoftText::SoftText() = default;
SoftText::~SoftText() = default;

std::unique_ptr<N_RGB_Image> SoftText::make_shadow(const std::string &text, int w, int h) {
  const int width = w + 2 * kSpare, height = h + 2 * kSpare;
  const N_Font font = n_font();
  const N_Fontsize size = n_size();
  N_Image_Surface surface(width, height);
  N_Surface_Device::push_current(&surface);
  n_rectf(0, 0, width, height, NTK_BLACK);
  n_font(font, size);
  n_color(NTK_WHITE);
  draw_line(text, kSpare, kSpare, w, h);
  N_Surface_Device::pop_current();
  n_font(font, size);
  const std::unique_ptr<N_RGB_Image> drawn(surface.image());
  if (!drawn || !drawn->array || drawn->d() < 3 || drawn->data_w() != width || drawn->data_h() != height)
    return nullptr;

  const auto wide = static_cast<std::size_t>(width), high = static_cast<std::size_t>(height);
  const auto depth = static_cast<std::size_t>(drawn->d());
  const std::size_t row = drawn->ld() ? static_cast<std::size_t>(drawn->ld()) : wide * depth;
  std::vector<unsigned char> dark(wide * high), copy;
  for (std::size_t y = 0; y < high; ++y)
    for (std::size_t x = 0; x < wide; ++x)
      dark[y * wide + x] = drawn->array[y * row + x * depth + 1];  // green: the middle of a pixel
  for (int pass = 0; pass < kPasses; ++pass) {
    for (std::size_t y = 0; y < high; ++y) blur_line(&dark[y * wide], width, 1, copy);
    for (std::size_t x = 0; x < wide; ++x) blur_line(&dark[x], height, wide, copy);
  }

  constexpr std::size_t kChannels = 4;
  auto *pixels = new unsigned char[wide * high * kChannels]();  // black; the image deletes it
  for (std::size_t i = 0; i < dark.size(); ++i)
    pixels[i * kChannels + 3] = static_cast<unsigned char>(std::min(dark[i] * kStrength / 100, 255));
  auto shadow = std::make_unique<N_RGB_Image>(pixels, width, height, static_cast<int>(kChannels));
  shadow->alloc_array = 1;
  return shadow;
}

void SoftText::draw(const std::string &text, int x, int y, int w, int h) {
  auto it = shadows_.find(text);
  if (it == shadows_.end()) it = shadows_.emplace(text, make_shadow(text, w, h)).first;
  if (it->second) it->second->draw(x - kSpare, y - kSpare + kDown);
  n_color(NTK_WHITE);
  draw_line(text, x, y, w, h);
}

}  // namespace nde
