// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "style_files.hpp"

#include <NTK/N_Theme.H>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <system_error>

#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kSuffix = ".theme.json", kJson = ".json";
constexpr std::uintmax_t kLargest = 1U << 20;  // those that come with NTK have a few kilobytes
constexpr std::size_t kLongestId = 60;         // NTK takes 100, and a number may follow
constexpr int kMostNumbers = 1000;

std::optional<std::string> contents(const fs::path &file) {
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return std::nullopt;
  const std::uintmax_t size = fs::file_size(file, error);
  if (error || size > kLargest) return std::nullopt;
  std::string out(static_cast<std::size_t>(size), '\0');
  std::ifstream in(file, std::ios::binary);
  if (!in.read(out.data(), static_cast<std::streamsize>(out.size()))) return std::nullopt;
  return out;
}

// Whole or not at all, for programs may look at any time.
bool write_whole(const fs::path &file, const std::string &text) {
  const fs::path part = file.string() + ".part";
  std::error_code error;
  {
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (!out) {
      fs::remove(part, error);
      return false;
    }
  }
  fs::rename(part, file, error);
  if (!error) return true;
  std::error_code none;
  fs::remove(part, none);
  return false;
}

}  // namespace

fs::path own_styles_folder() {
  const char *data = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
  if (data && *data == '/') return fs::path(data) / "ntk/themes";
  if (home && *home == '/') return fs::path(home) / ".local/share/ntk/themes";
  return {};
}

std::string style_id(std::string_view file_name) {
  for (const std::string_view end : {kSuffix, kJson})
    if (file_name.size() > end.size() && file_name.ends_with(end)) {
      file_name.remove_suffix(end.size());
      break;
    }
  std::string out;
  for (const char c : file_name) {
    if (out.size() >= kLongestId) break;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    else if (c >= 'A' && c <= 'Z') out += static_cast<char>(c - 'A' + 'a');
    else if (!out.empty() && out.back() != '-') out += '-';
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out.empty() ? "style" : out;
}

AddedStyle add_style(const fs::path &file, const fs::path &folder) {
  if (folder.empty()) return {{}, _("There is no home folder to put it in.")};
  const std::optional<std::string> text = contents(file);
  if (!text) return {{}, _("This file can't be read, or is too large to be a style.")};
  std::string why;
  const std::unique_ptr<N_Theme> theme(N_Theme::load(file.c_str(), &why));
  if (!theme) return {{}, nde::format(_("This file isn't a style that can be used: %s"), printable(why))};

  std::error_code error;
  fs::create_directories(folder, error);
  if (error) return {{}, nde::format(_("The style can't be saved: %s"), error.message())};
  // Also not the name of one that comes with NTK: programs that run know that one already.
  const std::vector<N_Theme::Info> all = N_Theme::list();
  const std::string wanted = style_id(file.filename().string());
  for (int number = 1; number <= kMostNumbers; ++number) {
    const std::string id = number == 1 ? wanted : wanted + "-" + std::to_string(number);
    const fs::path place = folder / (id + std::string(kSuffix));
    if (contents(place) == text) return {id, {}};  // it was added before
    if (fs::exists(fs::symlink_status(place, error)) || std::ranges::find(all, id, &N_Theme::Info::id) != all.end()) continue;
    if (!write_whole(place, *text)) break;
    return {id, {}};
  }
  return {{}, _("The style can't be saved in your home folder.")};
}

bool remove_style(const fs::path &file, const fs::path &folder) {
  if (folder.empty() || file.parent_path() != folder || !file.filename().string().ends_with(kSuffix)) return false;
  std::error_code error;
  fs::remove(file, error);
  return !error;
}

}  // namespace nde
