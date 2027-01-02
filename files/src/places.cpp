// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "places.hpp"

#include <algorithm>
#include <array>
#include <fstream>

#include "apps.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

struct Kind {
  std::string_view name;
  const char *icon;
};

}  // namespace

std::string folder_name(std::string_view kind) {
  if (kind == "DESKTOP") return _("Desktop");
  if (kind == "DOCUMENTS") return _("Documents");
  if (kind == "DOWNLOAD") return _("Downloads");
  if (kind == "MUSIC") return _("Music");
  if (kind == "PICTURES") return _("Pictures");
  return _("Videos");
}

const char *folder_icon(std::string_view kind) {
  constexpr std::array<Kind, 5> kIcons{{{"DESKTOP", "user-desktop-symbolic"},
                                        {"DOCUMENTS", "folder-documents-symbolic"},
                                        {"DOWNLOAD", "folder-download-symbolic"},
                                        {"MUSIC", "folder-music-symbolic"},
                                        {"PICTURES", "folder-pictures-symbolic"}}};
  const auto it = std::ranges::find(kIcons, kind, &Kind::name);
  return it == kIcons.end() ? "folder-videos-symbolic" : it->icon;
}

std::string shown_name(const fs::path &path) {
  return nde::printable(path.has_filename() ? path.filename().string() : path.string());
}

fs::path bookmarks_file() { return nde::config_folders().front() / "gtk-3.0" / "bookmarks"; }  // where most programs have them

// GTK's list: "file:///home/me/Music Songs", the name if it has one.
std::vector<std::pair<fs::path, std::string>> read_bookmarks(const fs::path &file) {
  std::vector<std::pair<fs::path, std::string>> out;
  std::ifstream in(file);
  constexpr std::size_t kMost = 100;
  for (std::string line; std::getline(in, line) && out.size() < kMost;) {
    const auto space = line.find(' ');
    const auto files = nde::files_from_addresses(line.substr(0, space));
    if (!files.empty()) out.emplace_back(files[0], space == std::string::npos ? "" : line.substr(space + 1));
  }
  return out;
}

}  // namespace nexo
