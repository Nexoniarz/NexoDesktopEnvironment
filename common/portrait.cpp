// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "portrait.hpp"

#include <NTK/N_JPEG_Image.H>
#include <NTK/N_PNG_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>

#include "picture_size.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

std::unique_ptr<N_RGB_Image> read_picture(const std::string &file) {
  if (file.empty() || !good_picture(file.c_str())) return nullptr;
  std::ifstream in(file, std::ios::binary);
  std::unique_ptr<N_RGB_Image> out;
  // Not a shared one: those stay as they were when the file changes.
  if (in.get() == 0x89) out = std::make_unique<N_PNG_Image>(file.c_str());
  else out = std::make_unique<N_JPEG_Image>(file.c_str());
  return out->fail() || out->w() <= 0 || out->h() <= 0 ? nullptr : std::move(out);
}

// By halves, as each step looks only at the nearest points.
std::unique_ptr<N_RGB_Image> scaled(const N_RGB_Image &image, int w, int h) {
  std::unique_ptr<N_Image> out(image.copy(image.w(), image.h()));
  while (out->w() > 2 * w && out->h() > 2 * h) out.reset(out->copy(out->w() / 2, out->h() / 2));
  if (out->w() != w || out->h() != h) out.reset(out->copy(w, h));
  std::unique_ptr<N_RGB_Image> pixels(dynamic_cast<N_RGB_Image *>(out.release()));
  if (pixels) pixels->normalize();  // a drawing has none before
  return pixels;
}

// How much of the pixel is inside of a square with round corners, from 0 to 1.
double inside(int x, int y, int side, int radius) {
  const auto beyond = [&](int at) {
    const double middle = at + 0.5;
    return std::max({radius - middle, middle - (side - radius), 0.0});
  };
  return std::clamp(radius - std::hypot(beyond(x), beyond(y)) + 0.5, 0.0, 1.0);
}

// The middle of the picture as a square whose corners can be seen through; `ground` is behind it.
std::unique_ptr<N_RGB_Image> rounded_square(const N_RGB_Image &image, int side, int radius, N_Color ground) {
  const double scale = static_cast<double>(side) / std::min(image.w(), image.h());
  const int w = std::max(side, static_cast<int>(std::lround(image.w() * scale)));
  const int h = std::max(side, static_cast<int>(std::lround(image.h() * scale)));
  const std::unique_ptr<N_RGB_Image> small = scaled(image, w, h);
  if (!small || small->data_w() != w || small->data_h() != h) return nullptr;
  const int depth = small->d(), line = small->ld() != 0 ? small->ld() : w * depth;
  const auto *from = reinterpret_cast<const unsigned char *>(small->data()[0]);
  std::array<unsigned char, 3> behind{};
  Ntk::get_color(ground, behind[0], behind[1], behind[2]);
  constexpr int kColours = 3, kDepth = 4, kOpaque = 255;
  const bool grey = depth < kColours, clear = depth == 2 || depth == kDepth;
  auto pixels = std::make_unique<unsigned char[]>(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * kDepth);
  unsigned char *to = pixels.get();
  for (int y = 0; y < side; ++y) {
    for (int x = 0; x < side; ++x, to += kDepth) {
      const unsigned char *point = from + static_cast<std::ptrdiff_t>((h - side) / 2 + y) * line + static_cast<std::ptrdiff_t>((w - side) / 2 + x) * depth;
      const int seen = clear ? point[depth - 1] : kOpaque;
      for (int c = 0; c < kColours; ++c)
        to[c] = static_cast<unsigned char>((point[grey ? 0 : c] * seen + behind[static_cast<std::size_t>(c)] * (kOpaque - seen)) / kOpaque);
      to[kColours] = static_cast<unsigned char>(std::lround(inside(x, y, side, radius) * kOpaque));
    }
  }
  auto out = std::make_unique<N_RGB_Image>(pixels.release(), side, side, kDepth);
  out->alloc_array = 1;  // it deletes the pixels
  return out;
}

// The first letter, which may have several bytes, as a capital.
std::string first_letter(const std::string &name) {
  std::size_t end = name.empty() ? 0 : 1;
  while (end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) ++end;
  constexpr std::size_t kLongest = 4;  // of one letter in UTF-8
  if (end == 0 || end > kLongest) return {};
  std::array<char, 16> upper{};
  const int size = n_utf_toupper(reinterpret_cast<const unsigned char *>(name.data()), static_cast<int>(end), upper.data());
  return {upper.data(), static_cast<std::size_t>(size)};
}

}  // namespace

std::string picture_of(const fs::path &home, const std::string &user) {
  for (const fs::path &file : {home / ".face", home / ".face.icon", fs::path("/var/lib/AccountsService/icons") / user}) {
    std::error_code error;
    if (fs::is_regular_file(file, error)) return file.string();
  }
  return {};
}

std::string real_name(const char *gecos, const std::string &user) {
  std::string out = gecos ? gecos : "";
  out = out.substr(0, out.find(','));
  return out.empty() ? user : out;
}

Self myself() {
  const passwd *user = getpwuid(getuid());
  if (!user) return {};
  const char *home = std::getenv("HOME");
  return {.name = user->pw_name, .shown = real_name(user->pw_gecos, user->pw_name), .home = home && *home ? home : user->pw_dir};
}

Portrait::Portrait(const std::string &shown, const std::string &file)
    : letter_(first_letter(printable(shown))), image_(read_picture(file)) {}

Portrait::Portrait(std::unique_ptr<N_RGB_Image> image) : image_(std::move(image)) {}

void Portrait::draw(int x, int y, int side) const {
  const int radius = std::min(N_Relief::radius(RELIEF_RADIUS_PLANE), side / 4);
  if (image_) {
    const N_Color ground = N_Relief::rgb(RELIEF_KEY);  // behind a picture that can be seen through
    if (const Made made{side, radius, ground}; !small_ || !(made == made_)) {
      small_ = rounded_square(*image_, side, radius, ground);
      made_ = made;
    }
    if (small_) return small_->draw(x, y);
  }
  N_Theme::fill_rounded(x, y, side, side, radius, N_Relief::rgb(RELIEF_KEY));
  n_color(N_Relief::rgb(RELIEF_ACCENT));
  n_font(NTK_HELVETICA_BOLD, side / 2);
  n_draw(letter_.c_str(), x, y, side, side, NTK_ALIGN_CENTER);
}

}  // namespace nde
