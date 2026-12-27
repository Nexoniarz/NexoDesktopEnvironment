// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "pins.hpp"

#include <algorithm>
#include <fstream>
#include <string_view>
#include <system_error>

namespace nde {

namespace {
constexpr std::string_view kKey = "pinned=";
constexpr std::size_t kMaxPins = 100;
}  // namespace

bool Pins::load() {
  std::ifstream in(file_);
  if (!in) return false;
  ids_.clear();
  for (std::string line; std::getline(in, line) && ids_.size() < kMaxPins;) {
    if (!line.starts_with(kKey)) continue;
    const std::string id = line.substr(kKey.size());
    if (!id.empty() && !contains(id)) ids_.push_back(id);
  }
  return true;
}

bool Pins::contains(const std::string &id) const {
  return std::ranges::find(ids_, id) != ids_.end();
}

bool Pins::toggle(const std::string &id) {
  std::vector<std::string> ids = ids_;
  if (std::erase(ids, id) == 0) ids.push_back(id);
  return set(std::move(ids));
}

bool Pins::set(std::vector<std::string> ids) {
  ids_ = std::move(ids);
  std::error_code error;
  std::filesystem::create_directories(file_.parent_path(), error);
  // First beside it, then in its place: never half a file.
  std::filesystem::path part = file_;
  part += ".part";
  {
    std::ofstream out(part, std::ios::trunc);
    out << "# The programs kept on the taskbar, from left to right.\n";
    for (const std::string &id : ids_) out << kKey << id << '\n';
    out.close();
    if (!out) return false;
  }
  std::filesystem::rename(part, file_, error);
  return !error;
}

}  // namespace nde
