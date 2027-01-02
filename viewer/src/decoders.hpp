// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Kinds of pictures that the toolkit can't read. All sizes come from files, which
// can claim anything: nothing here trusts them. Without the toolkit.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "pictures.hpp"

namespace nexo {

using Bytes = std::span<const unsigned char>;

// Points from the left to the right and down, each red, green, blue and opacity.
struct Points {
  static constexpr int kDepth = 4;
  int w = 0, h = 0;
  std::unique_ptr<std::uint8_t[]> rgba;
  double seconds = 0;  // until the next one, in an animation
};

// The first is all there is, or they are an animation. Empty: it can't be shown.
struct Decoded {
  std::vector<Points> frames;
  Turn turn;  // to be done afterwards
};

constexpr int kLongestSide = 30000;  // X can't have larger ones
constexpr std::size_t kMostBytes = std::size_t{1024} * 1024 * 1024;      // of one picture, unpacked
constexpr std::size_t kMostAnimated = std::size_t{768} * 1024 * 1024;    // of all pictures of an animation

constexpr std::size_t kAllPictures = SIZE_MAX;  // of an animation, if there is room

// Points of this size, or without any if it is too large.
Points make_points(std::uint64_t w, std::uint64_t h);
// As browsers do: what claims to have no time gets a tenth of a second.
double shown_for(double seconds);

Decoded decode_netpbm(Bytes file);  // PBM, PGM, PPM, PAM
Decoded decode_qoi(Bytes file);
Decoded decode_webp(Bytes file, std::size_t most = kAllPictures);
Decoded decode_tiff(Bytes file);  // the first page
Decoded decode_avif(Bytes file, std::size_t most = kAllPictures);
bool can_decode(Format format);   // some need a library that may be missing

// How many pictures a GIF has, without unpacking them.
std::size_t count_gif_frames(Bytes file);

}  // namespace nexo
