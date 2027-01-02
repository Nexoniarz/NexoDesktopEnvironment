// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "flatpak.hpp"

#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <filesystem>

#include "apps.hpp"

namespace nde {

namespace {

constexpr const char *kTool = "flatpak";
constexpr std::size_t kLongestText = 300;  // bytes, of what others have written
constexpr std::size_t kMostFound = 200;

std::vector<std::string_view> split(std::string_view text, char by) {
  std::vector<std::string_view> out;
  for (std::size_t at = 0; at <= text.size();) {
    const std::size_t end = std::min(text.find(by, at), text.size());
    out.push_back(text.substr(at, end - at));
    at = end + 1;
  }
  return out;
}

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r";
  const std::size_t from = text.find_first_not_of(kSpace);
  return from == std::string_view::npos ? std::string_view() : text.substr(from, text.find_last_not_of(kSpace) - from + 1);
}

// The names of remotes and branches: nothing that an argument could be mistaken for.
bool good_word(std::string_view text) {
  return !text.empty() && text.size() <= kLongestText && text[0] != '-' && std::ranges::all_of(text, [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
  });
}

// In English, as we read it.
std::vector<std::string> in_english(std::vector<std::string> command) {
  std::vector<std::string> out{"env", "-u", "LANGUAGE", "LC_ALL=C.UTF-8"};
  out.insert(out.end(), command.begin(), command.end());
  return out;
}

}  // namespace

bool has_flatpak() {
  const AppContext context = AppContext::from_environment();
  return std::ranges::any_of(context.path, [](const auto &folder) { return access((folder / kTool).c_str(), X_OK) == 0; });
}

bool is_flatpak_id(std::string_view text) {
  return good_word(text) && std::ranges::count(text, '.') >= 2 && text[0] != '.' && text.back() != '.';
}

std::vector<std::string> flatpak_search(const std::string &wanted) {
  return {kTool, "search", "--columns=application,name,description,version,branch,remotes", "--", wanted};
}

std::vector<std::string> flatpak_details(const StoreProgram &program, bool installed) {
  if (installed) return in_english({kTool, "info", program.id});
  return in_english({kTool, "remote-info", program.remote, program.id + "//" + program.branch});
}

// Whether it is for all users is where the remote has been set up.
std::vector<std::string> flatpak_install(const StoreProgram &program) {
  return {kTool, "install", "--noninteractive", "-y", program.remote, program.id + "//" + program.branch};
}

std::vector<std::string> flatpak_remove(const std::string &id) { return {kTool, "uninstall", "--noninteractive", "-y", id}; }

std::vector<StoreProgram> read_store(std::string_view answer) {
  std::vector<StoreProgram> out;
  for (const std::string_view line : split(answer, '\n')) {
    const auto parts = split(line, '\t');
    constexpr std::size_t kColumns = 6;
    if (parts.size() != kColumns || out.size() >= kMostFound) continue;
    const auto text = [&parts](std::size_t i) { return std::string(trimmed(parts[i]).substr(0, kLongestText)); };
    // Several remotes may have it: the first will do.
    const std::string remotes = text(5);
    StoreProgram program{text(0), text(1), text(2), text(3), text(4), remotes.substr(0, remotes.find(','))};
    if (!is_flatpak_id(program.id) || !good_word(program.branch) || !good_word(program.remote)) continue;
    if (program.name.empty()) program.name = program.id;
    if (std::ranges::find(out, program.id, &StoreProgram::id) == out.end()) out.push_back(std::move(program));
  }
  return out;
}

std::map<std::string, std::string> read_store_details(std::string_view answer) {
  std::map<std::string, std::string> out;
  for (const std::string_view line : split(answer, '\n')) {
    const std::size_t colon = line.find(": ");
    if (colon == std::string_view::npos) continue;
    const std::string_view key = trimmed(line.substr(0, colon)), value = trimmed(line.substr(colon + 2));
    constexpr std::size_t kLongestKey = 20;
    if (!key.empty() && key.size() <= kLongestKey && !value.empty()) out.emplace(key, value.substr(0, kLongestText));
  }
  return out;
}

std::string store_icon(const StoreProgram &program) {
  utsname machine{};
  if (!is_flatpak_id(program.id) || !good_word(program.remote) || uname(&machine) != 0) return {};
  std::vector<std::filesystem::path> places{data_folders().front() / "flatpak"};
  places.emplace_back("/var/lib/flatpak");  // where it is on every system, unless built for another place
  for (const auto &place : places)
    for (const char *size : {"128x128", "64x64"}) {
      const auto file = place / "appstream" / program.remote / machine.machine / "active/icons" / size / (program.id + ".png");
      std::error_code error;
      if (std::filesystem::is_regular_file(file, error)) return file.string();
    }
  return {};
}

}  // namespace nde
