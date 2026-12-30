// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "server.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <stdexcept>
#include <system_error>
#include <vector>

#include "processes.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kCookieBytes = 16;  // MIT-MAGIC-COOKIE-1 has 128 bits

std::string new_cookie() {
  std::string out(kCookieBytes, '\0');
  if (getentropy(out.data(), out.size()) != 0) throw std::system_error(errno, std::generic_category(), "getentropy");
  return out;
}

// One entry of an Xauthority file: for every host and display, as the number
// of the display isn't known before the server runs.
std::string authority(const std::string &cookie) {
  constexpr unsigned char kWild = 0xFF;  // FamilyWild, 65535
  std::string out{static_cast<char>(kWild), static_cast<char>(kWild)};
  const auto add = [&out](const std::string &part) {
    out += static_cast<char>(part.size() >> 8 & 0xFF);
    out += static_cast<char>(part.size() & 0xFF);
    out += part;
  };
  add("");  // the address
  add("");  // the display
  add("MIT-MAGIC-COOKIE-1");
  add(cookie);
  return out;
}

fs::path write_secret(const fs::path &folder, const std::string &text, uid_t user, gid_t group) {
  std::string name = (folder / "auth-XXXXXX").string();
  const int fd = mkstemp(name.data());  // for its owner alone
  if (fd < 0) throw std::system_error(errno, std::generic_category(), name);
  bool ok = fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  ok = ok && fchown(fd, user, group) == 0;
  const int error = errno;
  if (close(fd) != 0 || !ok) {
    unlink(name.c_str());
    throw std::system_error(ok ? errno : error, std::generic_category(), name);
  }
  return name;
}

}  // namespace

std::vector<std::string> lasting(const std::vector<std::string> &arguments) {
  const auto is_delay = [](const std::string &word) { return !word.empty() && word.find_first_not_of("0123456789") == std::string::npos; };
  std::vector<std::string> out;
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    if (arguments[i] != "-terminate") out.push_back(arguments[i]);
    else if (i + 1 < arguments.size() && is_delay(arguments[i + 1])) ++i;
  }
  return out;
}

XServer::XServer(const Config &config) : folder_(config.run_folder), cookie_(new_cookie()) {
  own_ = write_secret(folder_, authority(cookie_), geteuid(), getegid());
  std::array<int, 2> ready{};
  if (pipe(ready.data()) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
  start(config, ready[1]);
  close(ready[1]);
  // It writes the number of its display and a line break when it is ready.
  constexpr int kPatienceMs = 30'000;  // old graphics cards take their time
  std::string number;
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(kPatienceMs);
  while (pid_ > 0 && !number.ends_with('\n')) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
    pollfd wait{ready[0], POLLIN, 0};
    const int came = left > 0 ? poll(&wait, 1, static_cast<int>(left)) : 0;
    if (came < 0 && errno == EINTR) continue;
    char digit = 0;
    if (came <= 0 || read(ready[0], &digit, 1) != 1 || number.size() > 8) break;
    number += digit;
  }
  close(ready[0]);
  if (!number.ends_with('\n') || number.size() < 2) {
    stop_process(pid_);
    unlink(own_.c_str());
    throw std::runtime_error("the X server doesn't start: " + config.server);
  }
  display_ = ":" + number.substr(0, number.size() - 1);
}

void XServer::start(const Config &config, int ready) {
  std::vector<std::string> words{config.server};
  if (config.terminal > 0) words.push_back("vt" + std::to_string(config.terminal));
  if (!config.seat.empty() && config.seat != "seat0") words.insert(words.end(), {"-seat", config.seat});
  words.insert(words.end(), {"-displayfd", std::to_string(ready), "-auth", own_.string()});
  const std::vector<std::string> given = lasting(config.server_arguments);
  words.insert(words.end(), given.begin(), given.end());
  std::vector<char *> argv = pointers(words);
  pid_ = fork_plain();
  if (pid_ < 0) throw std::system_error(errno, std::generic_category(), "fork");
  if (pid_ > 0) return;
  // A group of its own: Ctrl+C in a terminal that tests us isn't for it.
  setpgid(0, 0);
  execv(argv[0], argv.data());
  _exit(127);
}

XServer::~XServer() {
  stop_process(pid_);
  for (const fs::path &file : {own_, given_})
    if (!file.empty()) unlink(file.c_str());
}

fs::path XServer::cookie_for(uid_t user, gid_t group) {
  if (!given_.empty()) unlink(given_.c_str());
  given_ = write_secret(folder_, authority(cookie_), user, group);
  return given_;
}

}  // namespace nexo
