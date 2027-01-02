// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "file_work.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <sstream>
#include <string_view>
#include <system_error>

#include "lines.hpp"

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

std::string file_address(const fs::path &file) { return "file://" + escape_path(file.string()); }

std::string short_place(const std::filesystem::path &folder) {
  std::string text = folder.string();
  if (const char *home = std::getenv("HOME"); home && home[0] == '/' && home[1] != '\0') {
    const std::string whole(home);
    if (text == whole || text.starts_with(whole + '/')) text.replace(0, whole.size(), "~");
  }
  return text;
}

std::string unescape_path(const std::string &escaped) {
  const auto digit = [](char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  std::string out;
  for (std::size_t i = 0; i < escaped.size(); ++i) {
    const int high = escaped[i] == '%' && i + 2 < escaped.size() ? digit(escaped[i + 1]) : -1;
    const int low = high >= 0 ? digit(escaped[i + 2]) : -1;
    if (low >= 0) i += 2;
    out += low >= 0 ? static_cast<char>(high * 16 + low) : escaped[i];
  }
  return out;
}

std::vector<fs::path> files_from_addresses(const std::string &text) {
  std::vector<fs::path> out;
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\0')) line.pop_back();
    constexpr std::string_view kScheme = "file://";
    if (!line.starts_with(kScheme)) continue;
    line.erase(0, kScheme.size());
    const std::size_t slash = line.find('/');  // before it is a computer's name, or nothing
    if (slash == std::string::npos) continue;
    if (const std::string host = line.substr(0, slash); !host.empty() && host != "localhost") continue;
    const std::string path = unescape_path(line.substr(slash));
    if (path.find('\0') == std::string::npos) out.emplace_back(path);
  }
  return out;
}

std::string free_name(const fs::path &folder, const std::string &name) {
  const std::string ending = fs::path(name).extension().string(), stem = fs::path(name).stem().string();
  for (int number = 1; number < kMostTries; ++number) {
    std::string wanted = number == 1 ? name : numbered(stem, number) + ending;
    if (!is_taken(folder / wanted)) return wanted;
  }
  return {};
}

namespace {

// The highest folder that is on the same disk as the file.
fs::path top_of_disk(const fs::path &file) {
  fs::path at = file.parent_path();
  struct stat info {}, above {};
  if (stat(at.c_str(), &info) != 0) return {};
  while (at.has_relative_path() && stat(at.parent_path().c_str(), &above) == 0 && above.st_dev == info.st_dev)
    at = at.parent_path();
  return at;
}

int put_into(const fs::path &file, const fs::path &trash, const fs::path &noted_place, fs::path *where) {
  for (const fs::path &folder : {trash, trash / "info", trash / "files"})
    if (const int error = make_private(folder)) return error;

  const std::time_t now = std::time(nullptr);
  std::tm local{};
  std::array<char, 32> date{};
  if (!localtime_r(&now, &local) ||
      std::strftime(date.data(), date.size(), "%Y-%m-%dT%H:%M:%S", &local) == 0)
    return EOVERFLOW;
  const std::string text = "[Trash Info]\nPath=" + escape_path(noted_place.string()) +
                           "\nDeletionDate=" + date.data() + "\n";

  // The note's name is longer, and there may be a number; it keeps the whole one.
  constexpr std::size_t kLongest = 230;  // of the 255 bytes that file systems have
  std::string short_name = file.filename().string();
  if (short_name.size() > kLongest) {
    std::size_t end = kLongest;
    while (end > 0 && (static_cast<unsigned char>(short_name[end]) & 0xC0U) == 0x80U) --end;  // whole letters
    short_name.resize(end > 0 ? end : kLongest);
  }
  for (int number = 1; number < kMostTries; ++number) {
    const std::string name = numbered(short_name, number);
    const fs::path info = trash / "info" / (name + ".trashinfo"), target = trash / "files" / name;
    // The note comes first: whoever makes it has the name.
    const int fd = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0 && errno == EEXIST) continue;
    if (fd < 0) return errno;
    int error = write_all(fd, text);
    if (close(fd) != 0 && error == 0) error = errno;
    const bool taken = error == 0 && is_taken(target);  // somebody has left it without a note
    if (error == 0 && !taken && rename(file.c_str(), target.c_str()) != 0) error = errno;
    if (error == 0 && !taken) {
      if (where) *where = target;
      return 0;
    }
    unlink(info.c_str());
    if (!taken) return error;
  }
  return EEXIST;
}

bool is_ours(const fs::path &folder) {  // a real folder of this user
  struct stat info {};
  return lstat(folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == geteuid();
}

// One that all users have together may only be used if it is safe.
bool is_shared_trash(const fs::path &folder) {
  struct stat info {};
  return lstat(folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && (info.st_mode & S_ISVTX) != 0;
}

}  // namespace

int move_to_trash(const fs::path &file, const fs::path &data_home, fs::path *where) {
  const int error = put_into(file, data_home / "Trash", file, where);
  if (error != EXDEV) return error;
  const fs::path top = top_of_disk(file);
  if (top.empty() || top == file) return error;
  const std::string user = std::to_string(geteuid());
  const fs::path noted = file.lexically_relative(top);
  if (is_shared_trash(top / ".Trash") && put_into(file, top / ".Trash" / user, noted, where) == 0) return 0;
  const fs::path own = top / (".Trash-" + user);
  if (const int failed = make_private(own); failed != 0 || !is_ours(own)) return EXDEV;
  return put_into(file, own, noted, where) == 0 ? 0 : EXDEV;
}

std::vector<fs::path> trashes_of_disk(const fs::path &top) {
  const std::string user = std::to_string(geteuid());
  std::vector<fs::path> out;
  if (is_shared_trash(top / ".Trash") && is_ours(top / ".Trash" / user)) out.push_back(top / ".Trash" / user);
  if (is_ours(top / (".Trash-" + user))) out.push_back(top / (".Trash-" + user));
  return out;
}

bool is_in_trash(const fs::path &file) {
  const fs::path files = file.parent_path(), trash = files.parent_path();
  return files.filename() == "files" && (trash.filename() == "Trash" || trash.filename().string().starts_with(".Trash-") ||
                                         trash.parent_path().filename() == ".Trash");
}

fs::path trash_note(const fs::path &trashed) {
  return trashed.parent_path().parent_path() / "info" / (trashed.filename().string() + ".trashinfo");
}

fs::path original_place(const fs::path &trashed) {
  fs::path out;
  read_lines(trash_note(trashed), [&out](std::string_view name, const std::string &value) {
    if (name == "Path") out = unescape_path(value);
  });
  if (out.empty() || out.is_absolute()) return out;
  // Of the trash of another disk: from the top of that one, and not out of it.
  for (const fs::path &part : out)
    if (part == "..") return {};
  const fs::path trash = trashed.parent_path().parent_path();
  const fs::path top = trash.parent_path().filename() == ".Trash" ? trash.parent_path().parent_path() : trash.parent_path();
  return top / out;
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

int make_file(const fs::path &parent, std::string &name) {
  name = free_name(parent, name);
  if (name.empty()) return EEXIST;
  constexpr mode_t kUsual = 0666;  // less what the user's umask takes
  const int fd = open((parent / name).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, kUsual);
  if (fd < 0) return errno;
  return close(fd) == 0 ? 0 : errno;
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
