// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "wallpaper_list.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <string_view>
#include <system_error>

#include "apps.hpp"
#include "file_work.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

bool is_picture(const fs::path &file) {
  std::string end = file.extension().string();
  std::ranges::transform(end, end.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return (end == ".png" || end == ".jpg" || end == ".jpeg") && !file.filename().string().starts_with('.');
}

}  // namespace

std::vector<fs::path> pictures_in(const fs::path &folder, std::size_t most) {
  constexpr int kDeepest = 2;
  constexpr std::size_t kMostLooked = 20000;  // somebody may choose "/"
  std::vector<fs::path> out;
  std::error_code error;
  std::size_t looked = 0;
  fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error);
  for (; !error && it != fs::recursive_directory_iterator() && out.size() < most && ++looked < kMostLooked; it.increment(error)) {
    std::error_code problem;
    if (it.depth() >= kDeepest || it->path().filename().string().starts_with('.')) it.disable_recursion_pending();
    if (is_picture(it->path()) && it->is_regular_file(problem)) out.push_back(it->path());
  }
  std::ranges::sort(out);
  return out;
}

fs::path own_backgrounds() { return data_folders().front() / "backgrounds"; }

fs::path pictures_folder() {
  const char *start = std::getenv("HOME");
  if (!start || *start != '/') return {};
  const fs::path home = start;
  fs::path out = home / "Pictures";
  // "$HOME/Pictures", in quotes
  read_lines(config_folders().front() / "user-dirs.dirs", [&](std::string_view key, const std::string &value) {
    if (key != "XDG_PICTURES_DIR" || value.size() < 2 || value.front() != '"' || value.back() != '"') return;
    const std::string inside = value.substr(1, value.size() - 2);
    constexpr std::string_view kHome = "$HOME/";
    if (inside.starts_with(kHome)) out = home / inside.substr(kHome.size());
    else if (inside.starts_with('/')) out = inside;
  });
  return out;
}

std::vector<PictureFolder> picture_folders() {
  using Kind = PictureFolder::Kind;
  std::vector<PictureFolder> out{{Kind::Own, own_backgrounds()}};
  if (const fs::path pictures = pictures_folder(); !pictures.empty()) out.push_back({Kind::Pictures, pictures});
  const std::vector<fs::path> data = data_folders();
  for (std::size_t i = 1; i < data.size(); ++i)
    for (const char *name : {"backgrounds", "wallpapers"}) out.push_back({Kind::System, data[i] / name});
  std::erase_if(out, [](const PictureFolder &one) { return pictures_in(one.folder, 1).empty(); });
  return out;
}

fs::path next_picture(const std::vector<fs::path> &all, const fs::path &current, bool shuffled, std::uint32_t chance) {
  if (all.empty()) return {};
  const auto it = std::ranges::find(all, current);
  if (it == all.end()) return all[shuffled ? chance % all.size() : 0];
  const auto at = static_cast<std::size_t>(it - all.begin());
  if (all.size() == 1) return current;
  const std::size_t step = shuffled ? 1 + chance % (all.size() - 1) : 1;
  return all[(at + step) % all.size()];
}

std::map<std::string, std::string> read_monitor_pictures(const std::string &text) {
  std::map<std::string, std::string> out;
  for (std::string_view rest = text; !rest.empty();) {
    const std::string_view one = rest.substr(0, rest.find(';'));
    const auto equals = one.find('=');
    if (equals != std::string_view::npos && equals > 0) {
      const std::string file = unescape_path(std::string(one.substr(equals + 1)));
      if (file.starts_with('/')) out[std::string(one.substr(0, equals))] = file;
    }
    rest.remove_prefix(std::min(one.size() + 1, rest.size()));
  }
  return out;
}

std::string monitor_pictures_text(const std::map<std::string, std::string> &pictures) {
  std::string out;
  for (const auto &[monitor, file] : pictures) {
    if (file.empty()) continue;
    if (!out.empty()) out += ';';
    out += monitor + "=" + escape_path(file);
  }
  return out;
}

}  // namespace nde
