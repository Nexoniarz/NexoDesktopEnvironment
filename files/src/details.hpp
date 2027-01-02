// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What there is to know about files and folders besides their names, for the window
// with their properties. It reads much, so it is for a thread of its own.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mounts.hpp"

namespace nexo {

// Of files and folders with all that is in them.
struct TreeDetails {
  struct Named {
    std::filesystem::path path;
    std::uint64_t bytes = 0;
    std::int64_t time = 0;
  };
  std::uint64_t bytes = 0, on_disk = 0;  // what is in two places by hard links is on the disk once
  std::uint64_t files = 0, folders = 0, hidden = 0, links = 0;  // without the folders asked about
  std::uint64_t unread = 0;  // folders that the user may not look into
  Named largest, newest;     // files
  std::map<std::string, std::uint64_t> endings;  // "jpg": 12
};
TreeDetails look_through(const std::vector<std::filesystem::path> &files, const std::atomic<bool> &stop);
// The endings that are there most, the first ones first.
std::vector<std::pair<std::string, std::uint64_t>> most_common(const TreeDetails &tree, std::size_t count);

struct FileDetails {
  std::int64_t created = 0;  // 0: the system doesn't say
  std::optional<std::pair<unsigned, unsigned>> picture;  // width and height
  std::string machine;       // that a program is for: "x86-64"
  std::optional<std::uint64_t> lines;  // of a text
  std::optional<nde::Mount> disk;
  std::uint64_t room = 0, free = 0;  // of that disk
};
FileDetails look_at(const std::filesystem::path &file, const std::string &type, const std::atomic<bool> &stop);

// The mount with this path, which is whole and without links.
std::optional<nde::Mount> mount_of(const std::filesystem::path &path, const std::vector<nde::Mount> &mounts);

// By the first bytes of an ELF program or library; "" for everything else.
std::string machine_of(std::string_view head);

// What ffprobe says about music and films.
struct Media {
  double seconds = 0;
  std::uint64_t bits = 0;  // in a second
  std::string title, artist, album, year;
  std::string video, audio;  // "h264"
  int width = 0, height = 0, rate = 0, channels = 0;  // `rate`: samples in a second
  double frames = 0;         // in a second
};
std::vector<std::string> media_command(const std::filesystem::path &file);
std::optional<Media> parse_media(const std::string &output);
std::string length_text(double seconds);  // "1:02:03"

// As others write it, to compare; "" if the file can't be read or `stop` came.
std::string sha256_of(const std::filesystem::path &file, const std::atomic<bool> &stop);

}  // namespace nexo
