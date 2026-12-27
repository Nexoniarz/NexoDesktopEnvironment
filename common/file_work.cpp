// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "file_work.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <string_view>
#include <system_error>

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr int kMostTries = 10000;  // names that are taken

bool is_taken(const fs::path &file) {  // also a link to nowhere
  struct stat info {};
  return lstat(file.c_str(), &info) == 0;
}

int make_private(const fs::path &folder) {
  std::error_code error;
  fs::create_directories(folder.parent_path(), error);
  if (error) return error.value();
  constexpr mode_t kOnlyOurs = 0700;
  return mkdir(folder.c_str(), kOnlyOurs) == 0 || errno == EEXIST ? 0 : errno;
}

int write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t n = write(fd, text.data(), text.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return errno;
    text.remove_prefix(static_cast<std::size_t>(n));
  }
  return 0;
}

std::string numbered(const std::string &name, int number) {
  return number == 1 ? name : name + " " + std::to_string(number);
}

}  // namespace

std::string escape_path(const std::string &path) {
  constexpr std::string_view kPlain = "-._~/";
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string out;
  for (const char c : path) {
    const auto ch = static_cast<unsigned char>(c);
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
        kPlain.find(c) != std::string_view::npos) {
      out += c;
    } else {
      out += '%';
      out += kDigits[ch >> 4];
      out += kDigits[ch & 0xF];
    }
  }
  return out;
}

int move_to_trash(const fs::path &file, const fs::path &data_home) {
  const fs::path trash = data_home / "Trash";
  for (const fs::path &folder : {trash, trash / "info", trash / "files"})
    if (const int error = make_private(folder)) return error;

  const std::time_t now = std::time(nullptr);
  std::tm local{};
  std::array<char, 32> date{};
  if (!localtime_r(&now, &local) ||
      std::strftime(date.data(), date.size(), "%Y-%m-%dT%H:%M:%S", &local) == 0)
    return EOVERFLOW;
  const std::string text = "[Trash Info]\nPath=" + escape_path(file.string()) +
                           "\nDeletionDate=" + date.data() + "\n";

  for (int number = 1; number < kMostTries; ++number) {
    const std::string name = numbered(file.filename().string(), number);
    const fs::path info = trash / "info" / (name + ".trashinfo"), target = trash / "files" / name;
    // The note comes first: whoever makes it has the name.
    const int fd = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0 && errno == EEXIST) continue;
    if (fd < 0) return errno;
    int error = write_all(fd, text);
    if (close(fd) != 0 && error == 0) error = errno;
    const bool taken = error == 0 && is_taken(target);  // somebody has left it without a note
    if (error == 0 && !taken && rename(file.c_str(), target.c_str()) != 0) error = errno;
    if (error == 0 && !taken) return 0;
    unlink(info.c_str());
    if (!taken) return error;
  }
  return EEXIST;
}

int rename_file(const fs::path &file, const std::string &name) {
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
      name.find('\0') != std::string::npos)
    return EINVAL;
  const fs::path target = file.parent_path() / name;
  if (target == file) return 0;
  if (is_taken(target)) return EEXIST;
  return rename(file.c_str(), target.c_str()) == 0 ? 0 : errno;
}

int make_folder(const fs::path &parent, std::string &name) {
  for (int number = 1; number < kMostTries; ++number) {
    constexpr mode_t kUsual = 0777;  // less what the user's umask takes
    const std::string free_name = numbered(name, number);
    if (mkdir((parent / free_name).c_str(), kUsual) == 0) {
      name = free_name;
      return 0;
    }
    if (errno != EEXIST) return errno;
  }
  return EEXIST;
}

}  // namespace nde
