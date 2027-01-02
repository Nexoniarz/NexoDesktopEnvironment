// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "output.hpp"

#include <NTK/N_PNG_Image.H>
#include <stdlib.h>
#include <unistd.h>

#include <array>
#include <ctime>
#include <fstream>
#include <iterator>
#include <memory>
#include <string_view>
#include <system_error>

#include "file_work.hpp"
#include "i18n.hpp"
#include "picture.hpp"
#include "text.hpp"
#include "wallpaper_list.hpp"

namespace nde {

namespace fs = std::filesystem;

fs::path new_file() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  std::array<char, 32> time{};
  if (!localtime_r(&now, &local) || std::strftime(time.data(), time.size(), "%Y-%m-%d %H-%M-%S", &local) == 0) return {};
  // TRANSLATORS: the folder for pictures of the screen, inside of the one for pictures
  const fs::path pictures = pictures_folder();
  if (pictures.empty()) return {};
  const fs::path folder = pictures / _("Screenshots");
  std::error_code error;
  fs::create_directories(folder, error);
  // TRANSLATORS: the name of a file; %s is the date and time
  const std::string name = free_name(folder, nde::format(_("Screenshot %s.png"), std::string(time.data())));
  return error || name.empty() ? fs::path() : folder / name;
}

// NTK writes only into files, and doesn't tell when a disk is full.
std::string png_of(const Shot &shot) {
  if (shot.area().empty()) return {};
  std::error_code error;
  std::string name = (fs::temp_directory_path(error) / "nexo-screenshot-XXXXXX").string();
  const int fd = error ? -1 : mkstemp(name.data());
  if (fd < 0) return {};
  close(fd);
  std::string png;
  if (n_write_png(name.c_str(), shot.rgb.data(), shot.w, shot.h, 3) == 0) {
    std::ifstream in(name, std::ios::binary);
    png.assign(std::istreambuf_iterator<char>(in), {});
  }
  fs::remove(name, error);
  constexpr std::string_view kEnd("IEND\xAE\x42\x60\x82", 8);
  return png.ends_with(kEnd) ? png : std::string();
}

namespace {

bool write_to(const fs::path &file, const std::string &png) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(png.data(), static_cast<std::streamsize>(png.size()));
  out.close();
  return out.good();
}

}  // namespace

// An old picture is replaced only when the new one is whole: a full disk must not cost both.
bool write_picture(const fs::path &file, const std::string &png) {
  if (png.empty() || file.empty()) return false;
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return write_to(file, png);
  const fs::path real = fs::canonical(file, error);  // a link stays one
  if (error || access(real.c_str(), W_OK) != 0) return false;
  std::string beside = (real.parent_path() / ".nexo-screenshot-XXXXXX").string();
  const int fd = mkstemp(beside.data());
  if (fd < 0) return write_to(real, png);  // the folder can't be written to, but the file can
  close(fd);
  bool worked = write_to(beside, png);
  if (worked) fs::permissions(beside, fs::status(real, error).permissions(), error);
  if (worked) fs::rename(beside, real, error);
  worked = worked && !error;
  if (!worked) fs::remove(beside, error);
  return worked;
}

// What can be seen through is white, as on paper.
Shot empty_picture() {
  constexpr int kWide = 1280, kHigh = 720;
  constexpr unsigned char kWhite = 255;
  return {kWide, kHigh, std::vector<unsigned char>(static_cast<std::size_t>(kWide) * kHigh * 3, kWhite)};
}

std::optional<Shot> read_picture(const fs::path &file) {
  const std::unique_ptr<N_RGB_Image> image = nexo::Picture::first(file);
  if (!image || image->data_w() <= 0 || image->data_h() <= 0 || image->d() < 1) return std::nullopt;
  const int depth = image->d(), step = image->ld() ? image->ld() : image->data_w() * depth;
  const bool colours = depth >= 3, clear = depth == 2 || depth == 4;
  constexpr int kFull = 255;
  Shot out{image->data_w(), image->data_h(), {}};
  out.rgb.reserve(static_cast<std::size_t>(out.w) * static_cast<std::size_t>(out.h) * 3);
  for (int y = 0; y < out.h; ++y) {
    const uchar *at = image->array + static_cast<std::ptrdiff_t>(y) * step;
    for (int x = 0; x < out.w; ++x, at += depth) {
      const int cover = clear ? at[depth - 1] : kFull;
      for (int i = 0; i < 3; ++i) out.rgb.push_back(static_cast<unsigned char>((at[colours ? i : 0] * cover + kFull * (kFull - cover)) / kFull));
    }
  }
  return out;
}

}  // namespace nde
