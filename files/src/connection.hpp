// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Drives in the network, through gvfs and its program "gio": once connected,
// they are a folder like any other.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "addresses.hpp"
#include "command.hpp"

namespace nexo {

struct Login {
  std::string user, domain, password;
};

// How the user is asked.
struct Questions {
  struct Wanted {
    std::string text;  // from the server's side, in English
    bool user = false, domain = false;
    bool again = false;  // the last answer was wrong
  };
  std::function<std::optional<Login>(const Wanted &wanted, const Login &before)> login;  // nullopt: never mind
  std::function<int(const std::string &text, const std::vector<std::string> &answers)> choice;  // -1: never mind
};

class Connection {
 public:
  // `done` comes once: the folder where the drive is, or what went wrong; both
  // are empty when the user has changed their mind. It may delete this.
  Connection(std::string address, Questions questions,
             std::function<void(const std::filesystem::path &folder, const std::string &error)> done);

 private:
  void ask_where(bool connected);
  void connect();
  void hear(std::string &text);
  void end(const std::filesystem::path &folder, const std::string &error);

  std::string address_;
  Questions questions_;
  std::function<void(const std::filesystem::path &, const std::string &)> done_;
  std::optional<Login> login_;
  Login last_;
  bool asked_ = false, given_up_ = false;
  std::unique_ptr<nde::Command> command_;
};

// What is in the network, or which shares a server has.
std::unique_ptr<nde::Command> list_network(
    const std::string &address,
    std::function<void(const std::vector<NetworkDrive> &found, const std::string &error)> done);

std::unique_ptr<nde::Command> disconnect(const std::filesystem::path &folder,
                                    std::function<void(const std::string &error)> done);

bool has_network();                                  // whether gvfs is there
std::filesystem::path mounts_folder();               // where gvfs has its drives
bool is_remote(const std::filesystem::path &path);   // on one of them: a look there may take long
std::vector<std::filesystem::path> connected_drives();

}  // namespace nexo
