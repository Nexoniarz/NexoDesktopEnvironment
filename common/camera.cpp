// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "camera.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace nde {

namespace {

namespace fs = std::filesystem;
constexpr double kEvery = 2;  // seconds; nobody tells about it
constexpr std::string_view kPrefix = "video";

std::vector<fs::path> entries(const fs::path &folder) {
  std::vector<fs::path> out;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    out.push_back(it->path());
  return out;
}

bool is_number(const std::string &name) {
  return !name.empty() && std::ranges::all_of(name, [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace

Camera::Camera(std::function<void()> changed) : changed_(std::move(changed)) {
  const char *folder = std::getenv("NDE_CAMERA_DIR");  // for the tests
  devices_ = folder ? folder : "/dev";
  on_time(this);
}

Camera::~Camera() { Ntk::remove_timeout(on_time, this); }

void Camera::on_time(void *self) {
  static_cast<Camera *>(self)->look();
  Ntk::add_timeout(kEvery, on_time, self);
}

void Camera::look() {
  std::error_code error;
  const bool there = fs::is_directory("/proc/self/fd", error) &&
                     std::ranges::any_of(entries(devices_), [](const fs::path &p) {
                       return p.filename().string().starts_with(kPrefix);
                     });
  std::vector<std::string> users;
  if (there) {
    const std::string start = (devices_ / kPrefix).string();
    for (const fs::path &process : entries("/proc")) {
      if (!is_number(process.filename().string())) continue;
      const bool uses = std::ranges::any_of(entries(process / "fd"), [&](const fs::path &fd) {
        std::error_code gone;
        return fs::read_symlink(fd, gone).string().starts_with(start);
      });
      std::string name;
      if (uses && std::getline(std::ifstream(process / "comm"), name)) users.push_back(name);
    }
    std::ranges::sort(users);
    const auto twice = std::ranges::unique(users);
    users.erase(twice.begin(), twice.end());
  }
  if (std::exchange(available_, there) == there && users == users_) return;
  users_ = std::move(users);
  changed_();
}

}  // namespace nde
