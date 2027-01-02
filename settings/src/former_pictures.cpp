// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "former_pictures.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>

namespace nexo {

namespace fs = std::filesystem;

namespace {

// Empty without a home directory.
fs::path folder() {
  const char *data = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
  const fs::path base = data && *data == '/' ? fs::path(data) : home && *home == '/' ? fs::path(home) / ".local/share" : fs::path();
  return base.empty() ? base : base / "nexo" / "portraits";
}

// A name from what is in it (FNV-1a), so that the same picture is there once.
std::string name_of(const std::string &content) {
  constexpr std::uint64_t kStart = 14695981039346656037U, kPrime = 1099511628211U;
  std::uint64_t sum = kStart;
  for (const char c : content) sum = (sum ^ static_cast<unsigned char>(c)) * kPrime;
  std::string name;
  constexpr int kDigits = 16, kBits = 4;
  for (int i = 0; i < kDigits; ++i, sum >>= kBits) name += "0123456789abcdef"[sum & 0xF];
  return name;
}

}  // namespace

bool keep_picture(const fs::path &picture) {
  std::error_code error;
  if (!fs::is_regular_file(picture, error)) return true;  // there was none
  const fs::path to = folder();
  std::ifstream in(picture, std::ios::binary);
  const std::string content{std::istreambuf_iterator<char>(in), {}};
  if (!in || to.empty()) return false;
  fs::create_directories(to, error);
  if (error) return false;
  const fs::path file = to / name_of(content);
  if (!fs::exists(file, error)) {
    const fs::path part = file.string() + ".part";  // half a picture is none
    std::ofstream out(part, std::ios::binary);
    out << content;
    out.close();
    if (out) fs::rename(part, file, error);
    if (!out || error) {
      fs::remove(part, error);
      return false;
    }
  }
  fs::last_write_time(file, fs::file_time_type::clock::now(), error);  // only for the order
  return true;
}

std::vector<fs::path> former_pictures() {
  std::vector<std::pair<fs::file_time_type, fs::path>> found;
  const fs::path in = folder();
  std::error_code error;
  if (in.empty()) return {};
  for (fs::directory_iterator it(in, error), end; !error && it != end; it.increment(error)) {
    std::error_code unknown;
    if (it->path().extension() == ".part" || !it->is_regular_file(unknown)) continue;
    const fs::file_time_type time = it->last_write_time(unknown);
    if (!unknown) found.emplace_back(time, it->path());
  }
  std::ranges::sort(found, std::ranges::greater{});
  std::vector<fs::path> out;
  for (auto &[time, file] : found) out.push_back(std::move(file));
  return out;
}

}  // namespace nexo
