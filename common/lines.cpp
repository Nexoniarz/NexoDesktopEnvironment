// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "lines.hpp"

#include <cstdlib>
#include <fstream>
#include <system_error>

namespace nde {

bool read_lines(const std::filesystem::path &file,
                const std::function<void(std::string_view name, const std::string &value)> &set) {
  std::ifstream in(file);
  if (!in) return false;
  for (std::string line; std::getline(in, line);) {
    const auto equals = line.find('=');
    if (line.starts_with('#') || equals == std::string::npos) continue;
    set(std::string_view(line).substr(0, equals), line.substr(equals + 1));
  }
  return true;
}

bool write_file(const std::filesystem::path &file, const std::string &text) {
  std::error_code error;
  std::filesystem::create_directories(file.parent_path(), error);
  std::filesystem::path part = file;
  part += ".part";
  std::ofstream out(part, std::ios::trunc);
  out << text;
  out.close();
  if (!out) return false;
  // As private as it was.
  const std::filesystem::file_status old = std::filesystem::status(file, error);
  if (std::filesystem::exists(old)) std::filesystem::permissions(part, old.permissions(), error);
  std::filesystem::rename(part, file, error);
  return !error;
}

std::filesystem::path config_file(const char *name) {
  std::filesystem::path folder;
  // The specification of base directories: relative ones don't count.
  if (const char *set = std::getenv("XDG_CONFIG_HOME"); set && *set == '/') folder = set;
  else if (const char *home = std::getenv("HOME"); home && *home) folder = std::filesystem::path(home) / ".config";
  return folder / "nexo" / name;
}

}  // namespace nde
