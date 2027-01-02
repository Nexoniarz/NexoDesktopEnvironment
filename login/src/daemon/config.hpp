// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the administrator has chosen, and which sessions there are.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nexo {

struct Config {
  std::string server = NEXO_X_SERVER;
  std::vector<std::string> server_arguments{"-nolisten", "tcp", "-background", "none", "-noreset"};
  int terminal = 7;  // the virtual terminal; 0: the server finds one, or needs none
  std::string seat = "seat0";
  std::string greeter = NEXO_GREETER;
  std::string greeter_user = "nexo-greeter";
  std::string wrapper = NEXO_SESSION_WRAPPER;  // gets the session's command; "": it is run as it is
  std::vector<std::filesystem::path> session_folders{"/usr/local/share/xsessions", "/usr/share/xsessions"};
  std::string session = "nde";  // for those who haven't chosen any
  std::string auto_login;       // comes in without a password when the computer starts
  uid_t least_user = 1000, most_user = 60000;  // whom the list shows
  std::vector<std::string> hidden_users;
  std::string path = "/usr/local/bin:/usr/bin:/bin";
  std::filesystem::path run_folder = "/run/nexo-login", state_folder = "/var/lib/nexo-login";
};

// False if there is no such file. Mistakes are put into `warnings`.
bool read_config(const std::filesystem::path &file, Config &config, std::vector<std::string> &warnings);

struct SessionInfo {
  std::string id;    // "nde", the name of its file
  std::string name;  // for people
  std::string desktops;  // for XDG_CURRENT_DESKTOP: "One:Two"
  std::vector<std::string> command;
};
// The ones that can be started, by name.
std::vector<SessionInfo> find_sessions(const std::vector<std::filesystem::path> &folders, const std::string &path);

// The program itself, looked for in `path` like a shell does; "" if there is none.
std::string find_program(const std::string &name, const std::string &path);

// Whether it can be the name of a user, and nothing worse.
bool good_user_name(std::string_view name);

// Who came in last, and with which session.
class Memory {
 public:
  explicit Memory(std::filesystem::path folder) : file_(std::move(folder) / "last.conf") {}
  std::string user() const;
  std::string session_of(const std::string &user) const;
  bool remember(const std::string &user, const std::string &session) const;

 private:
  std::filesystem::path file_;
};

}  // namespace nexo
