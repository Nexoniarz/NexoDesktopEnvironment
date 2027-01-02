// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "saver_list.hpp"

#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <set>
#include <system_error>

#include "apps.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kTheirs = "xscreensaver:", kOwn = "own:";

// The value of name="…" in this tag.
std::string attribute(std::string_view tag, std::string_view name) {
  const std::string wanted = " " + std::string(name) + "=\"";
  const auto at = tag.find(wanted);
  if (at == std::string_view::npos) return {};
  const auto begin = at + wanted.size(), end = tag.find('"', begin);
  return end == std::string_view::npos ? std::string() : std::string(tag.substr(begin, end - begin));
}

bool can_run(const fs::path &file) {
  std::error_code error;
  return fs::is_regular_file(file, error) && access(file.c_str(), X_OK) == 0;
}

void by_name(std::vector<Saver> &savers) { std::ranges::sort(savers, {}, [](const Saver &s) { return std::pair(s.name, s.id); }); }

}  // namespace

bool is_scene(std::string_view id) { return std::ranges::find(kScenes, id) != kScenes.end(); }

std::optional<Described> read_description(std::string_view xml) {
  const auto begin = xml.find("<screensaver ");
  if (begin == std::string_view::npos) return std::nullopt;
  const auto end = xml.find('>', begin);
  if (end == std::string_view::npos) return std::nullopt;
  const std::string_view tag = xml.substr(begin, end - begin);
  Described out{attribute(tag, "name"), attribute(tag, "_label")};
  if (out.program.empty() || out.program.find('/') != std::string::npos || out.program[0] == '.') return std::nullopt;
  if (out.label.empty()) out.label = out.program;
  return out;
}

std::vector<Saver> xscreensavers(const std::vector<fs::path> &data) {
  std::vector<Saver> out;
  std::set<std::string> known;
  constexpr std::uintmax_t kBiggest = 1024 * 1024;  // they have some KiB
  for (const fs::path &share : data) {
    std::error_code error;
    for (const fs::directory_entry &entry : fs::directory_iterator(share / "xscreensaver/config", error)) {
      if (entry.path().extension() != ".xml" || entry.file_size(error) > kBiggest || error) continue;
      std::ifstream in(entry.path());
      const auto described = read_description(std::string(std::istreambuf_iterator<char>(in), {}));
      if (!described || known.contains(described->program)) continue;
      const fs::path normal = share.lexically_normal(), prefix = (normal.has_filename() ? normal : normal.parent_path()).parent_path();
      for (const char *folder : {"libexec/xscreensaver", "lib/xscreensaver", "lib64/xscreensaver", "bin"})
        if (const fs::path program = prefix / folder / described->program; can_run(program)) {
          known.insert(described->program);
          out.push_back({std::string(kTheirs) + described->program, described->label, program});
          break;
        }
    }
  }
  by_name(out);
  return out;
}

fs::path own_savers() { return data_folders().front() / "nexo/screensavers"; }

std::vector<Saver> savers_in(const fs::path &folder) {
  std::vector<Saver> out;
  std::error_code error;
  for (const fs::directory_entry &entry : fs::directory_iterator(folder, error))
    if (can_run(entry.path())) out.push_back({std::string(kOwn) + entry.path().filename().string(), entry.path().stem().string(), entry.path()});
  by_name(out);
  return out;
}

std::string add_saver(const fs::path &folder, const fs::path &program) {
  if (!program.is_absolute() || !can_run(program)) return {};
  std::error_code error;
  fs::create_directories(folder, error);
  const fs::path link = folder / program.filename();
  const std::string id = std::string(kOwn) + program.filename().string();
  if (fs::equivalent(link, program, error)) return id;  // it is there already
  if (fs::is_symlink(link, error)) fs::remove(link, error);  // an older one of that name
  fs::create_symlink(program, link, error);
  return error ? std::string() : id;
}

Saver saver_by_id(const std::string &id) {
  if (id.empty() || is_scene(id)) return {id, {}, {}};
  const std::vector<Saver> all = id.starts_with(kOwn) ? savers_in(own_savers()) : xscreensavers(data_folders());
  const auto it = std::ranges::find(all, id, &Saver::id);
  return it != all.end() ? *it : Saver{kFirstScene, {}, {}};
}

SaverSettings read_saver_settings(const fs::path &file) {
  SaverSettings out;
  read_lines(file, [&out](std::string_view key, const std::string &value) {
    if (key == "screensaver") out.id = value;
    if (key == "screensaver-pictures") out.pictures = value;
    if (key != "screensaver-after") return;
    std::uint32_t minutes = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), minutes);
    if (error == std::errc() && end == value.data() + value.size()) out.after = minutes;
  });
  return out;
}

}  // namespace nde
