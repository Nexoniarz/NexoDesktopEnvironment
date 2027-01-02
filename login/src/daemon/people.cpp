// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "people.hpp"

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <fstream>
#include <set>
#include <system_error>

#include "look_words.hpp"
#include "processes.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMostPeople = 100;
constexpr std::size_t kMostPicture = 4 * 1024 * 1024, kMostSettings = 64 * 1024;
constexpr std::size_t kMostWallpaper = 24 * 1024 * 1024, kMostWallpapers = 64 * 1024 * 1024;  // of one, and of all: they are kept in the memory
constexpr auto kPatience = std::chrono::seconds(3);  // homes may be far away, or gone

bool can_log_in(const passwd &entry, const Config &config) {
  if (entry.pw_uid < config.least_user || entry.pw_uid > config.most_user) return false;
  const std::string name = entry.pw_name, shell = entry.pw_shell ? entry.pw_shell : "";
  if (!good_user_name(name) || name == config.greeter_user || std::ranges::count(config.hidden_users, name) > 0) return false;
  return !shell.ends_with("/nologin") && !shell.ends_with("/false");
}

// "Name,Room,Phone": only the first is for others. "&" stands for the user's name.
std::string real_name(const passwd &entry) {
  std::string out = entry.pw_gecos ? entry.pw_gecos : "";
  out = out.substr(0, out.find(','));
  if (const auto at = out.find('&'); at != std::string::npos) out.replace(at, 1, entry.pw_name);
  std::erase_if(out, [](char c) { return static_cast<unsigned char>(c) < ' ' || c == '\x7f'; });
  return out.empty() ? entry.pw_name : out;
}

// Only a real file, and not more than this of it. Never waits, as a pipe would make us.
std::string read_file(const fs::path &file, std::size_t most) {
  const int fd = open(file.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
  if (fd < 0) return {};
  std::string out;
  struct stat what {};
  if (fstat(fd, &what) == 0 && S_ISREG(what.st_mode) && what.st_size > 0 && static_cast<std::uintmax_t>(what.st_size) <= most) {
    out.resize(static_cast<std::size_t>(what.st_size));
    std::size_t have = 0;
    while (have < out.size()) {
      const ssize_t got = read(fd, out.data() + have, out.size() - have);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0) break;
      have += static_cast<std::size_t>(got);
    }
    out.resize(have);
  }
  close(fd);
  return out;
}

bool write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t sent = write(fd, text.data(), text.size());
    if (sent < 0 && errno == EINTR) continue;
    if (sent <= 0) return false;
    text.remove_prefix(static_cast<std::size_t>(sent));
  }
  return true;
}

// The look in a line, how long the picture is in another, and then the picture and the wallpaper. Runs as the user, in a process of its own.
[[noreturn]] void send_home(const PersonInfo &person, int to) {
  if (!become(person.name, person.user, person.group)) _exit(1);
  const fs::path home = person.home;
  std::string picture = read_file(home / ".face", kMostPicture);
  if (picture.empty()) picture = read_file(home / ".face.icon", kMostPicture);
  const std::string settings = settings_for_login(read_file(home / ".config" / "nexo" / "settings.conf", kMostSettings));
  const std::string file = picture_of_settings(settings);
  const std::string head = look_of_settings(settings) + "\n" + std::to_string(picture.size()) + "\n";
  _exit(write_all(to, head) && write_all(to, picture) && (file.empty() || write_all(to, read_file(file, kMostWallpaper))) ? 0 : 1);
}

std::string ask_home(const PersonInfo &person) {
  std::array<int, 2> ends{};
  if (pipe(ends.data()) != 0) return {};
  const pid_t child = fork_plain();
  if (child == 0) {
    close(ends[0]);
    send_home(person, ends[1]);
  }
  close(ends[1]);
  std::string out;
  const auto until = std::chrono::steady_clock::now() + kPatience;
  std::array<char, 16384> part{};
  while (child > 0 && out.size() <= kMostPicture + kMostWallpaper + kMostSettings) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
    pollfd wait{ends[0], POLLIN, 0};
    const int came = left > 0 ? poll(&wait, 1, static_cast<int>(left)) : 0;
    if (came < 0 && errno == EINTR) continue;
    if (came <= 0) break;
    const ssize_t got = read(ends[0], part.data(), part.size());
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) break;
    out.append(part.data(), static_cast<std::size_t>(got));
  }
  close(ends[0]);
  if (child > 0) kill(child, SIGKILL);  // it has said everything, or takes too long
  while (child > 0 && waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
  return out;
}

bool is_picture(std::string_view bytes) {
  using namespace std::string_view_literals;
  return bytes.starts_with("\x89PNG\r\n\x1a\n"sv) || bytes.starts_with("\xff\xd8\xff"sv);
}

// What a process of the user has sent: not to be believed just because we have asked.
struct Home {
  std::string look = look_of_settings({}), picture, wallpaper;
};
Home read_home(const std::string &sent) {
  Home out;
  const auto line = sent.find('\n'), second = line == std::string::npos ? line : sent.find('\n', line + 1);
  if (second == std::string::npos) return out;
  out.look = look_of_words(sent.substr(0, line));
  std::size_t length = 0;
  const char *end = sent.data() + second;
  const auto [stop, error] = std::from_chars(sent.data() + line + 1, end, length);
  if (error != std::errc() || stop != end || length > sent.size() - second - 1) return out;
  out.picture = sent.substr(second + 1, length);
  out.wallpaper = sent.substr(second + 1 + length);
  return out;
}

// A copy that the greeter can read, and nobody else.
bool keep_for_greeter(const fs::path &file, const std::string &bytes, gid_t greeter_group) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << bytes;
  out.close();
  constexpr mode_t kForGroup = 0640;
  return out && chown(file.c_str(), 0, greeter_group) == 0 && chmod(file.c_str(), kForGroup) == 0;
}

}  // namespace

std::vector<PersonInfo> find_people(const Config &config) {
  std::vector<PersonInfo> out;
  std::set<std::string> known;
  setpwent();
  while (const passwd *entry = getpwent()) {
    if (out.size() >= kMostPeople) break;
    if (!can_log_in(*entry, config) || !known.insert(entry->pw_name).second) continue;
    PersonInfo person;
    person.name = entry->pw_name;
    person.shown = real_name(*entry);
    person.home = entry->pw_dir ? entry->pw_dir : "";
    person.user = entry->pw_uid;
    person.group = entry->pw_gid;
    out.push_back(std::move(person));
  }
  endpwent();
  std::ranges::sort(out, {}, &PersonInfo::shown);
  return out;
}

void read_homes(std::vector<PersonInfo> &people, const fs::path &folder, gid_t greeter_group) {
  std::size_t left = kMostWallpapers;
  // What somebody showed before, and maybe doesn't any more.
  std::error_code error;
  for (const PersonInfo &person : people)
    for (const char *end : {"", "-wallpaper"}) fs::remove(folder / (std::to_string(person.user) + end), error);
  for (PersonInfo &person : people) {
    Home home = read_home(ask_home(person));
    person.look = home.look;
    // What the administrator, or the system's own settings, have for them.
    if (!is_picture(home.picture)) home.picture = read_file(fs::path("/var/lib/AccountsService/icons") / person.name, kMostPicture);
    const std::string name = std::to_string(person.user);
    if (is_picture(home.picture) && keep_for_greeter(folder / name, home.picture, greeter_group)) person.picture = folder / name;
    if (!is_picture(home.wallpaper) || home.wallpaper.size() > left) continue;
    left -= home.wallpaper.size();
    if (keep_for_greeter(folder / (name + "-wallpaper"), home.wallpaper, greeter_group)) person.wallpaper = folder / (name + "-wallpaper");
  }
}

}  // namespace nexo
