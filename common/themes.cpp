// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "themes.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <set>
#include <string_view>
#include <system_error>

#include "apps.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

std::vector<std::string> find_themes(const std::vector<fs::path> &folders, const std::function<bool(const fs::path &)> &good) {
  std::set<std::string> out;
  for (const fs::path &folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error))
      if (good(it->path())) out.insert(it->path().filename().string());
  }
  return {out.begin(), out.end()};
}

}  // namespace

std::vector<std::string> gtk_themes(const std::vector<fs::path> &folders) {
  return find_themes(folders, [](const fs::path &theme) {
    std::error_code error;
    return !theme.filename().string().starts_with("NDE-") &&
           (fs::exists(theme / "gtk-3.0" / "gtk.css", error) || fs::exists(theme / "gtk-2.0" / "gtkrc", error));
  });
}

std::vector<std::string> icon_themes(const std::vector<fs::path> &folders) {
  return find_themes(folders, [](const fs::path &theme) {
    if (theme.filename() == "hicolor") return false;  // what all the others fall back to
    bool icons = false, hidden = false;
    read_lines(theme / "index.theme", [&](std::string_view key, const std::string &value) {
      if (key == "Directories") icons = !value.empty();
      if (key == "Hidden") hidden = value == "true";
    });
    return icons && !hidden;
  });
}

std::vector<fs::path> theme_folders(const std::string &kind) {
  std::vector<fs::path> out;
  if (const char *home = std::getenv("HOME"); home && *home == '/') out.push_back(fs::path(home) / ("." + kind));
  for (const fs::path &folder : data_folders()) out.push_back(folder / kind);
  return out;
}

}  // namespace nde
