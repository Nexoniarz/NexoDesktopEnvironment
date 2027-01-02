// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What can be shown while nobody is there: our own scenes, those of XScreenSaver if it is
// installed, and programs that the user has added. Without the toolkit.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

// Their names in the settings. "pictures" are those of a folder.
constexpr std::array<std::string_view, 9> kScenes{"ribbons", "bubbles", "stars", "fireworks", "tiles", "logo", "clock", "pictures", "black"};
constexpr const char *kFirstScene = "ribbons";
constexpr std::uint32_t kSaverAfter = 5;  // minutes, unless the user says something else

struct Saver {
  std::string id;                // "ribbons", "xscreensaver:glmatrix", "own:matrix"
  std::string name;              // for people; empty for our own scenes
  std::filesystem::path program;  // empty for our own scenes; it draws into a window of ours
  bool operator==(const Saver &) const = default;
};

bool is_scene(std::string_view id);

// The name in a description of XScreenSaver's, such as <screensaver name="glmatrix" _label="GLMatrix">.
struct Described {
  std::string program, label;
};
std::optional<Described> read_description(std::string_view xml);

// XScreenSaver's that are installed beside these folders of data ("/usr/share"), by name.
std::vector<Saver> xscreensavers(const std::vector<std::filesystem::path> &data);

std::filesystem::path own_savers();  // the folder for programs that the user adds
std::vector<Saver> savers_in(const std::filesystem::path &folder);
// A link there, as such a program may need what is beside it. Empty if that doesn't work.
std::string add_saver(const std::filesystem::path &folder, const std::filesystem::path &program);

// The one with this id; the first scene if it is gone. "" is none.
Saver saver_by_id(const std::string &id);

struct SaverSettings {
  std::string id = kFirstScene;
  std::uint32_t after = kSaverAfter;  // minutes; 0: never
  std::filesystem::path pictures;
};
SaverSettings read_saver_settings(const std::filesystem::path &file);

}  // namespace nde
