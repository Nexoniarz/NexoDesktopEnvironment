// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Who can log in here, with their pictures and colours.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <string>
#include <vector>

#include "config.hpp"

namespace nexo {

struct PersonInfo {
  std::string name;     // the one to log in with
  std::string shown;    // the real name, if the system knows it
  std::string home;
  uid_t user = 0;
  gid_t group = 0;
  std::filesystem::path picture;  // a copy that the greeter can read; empty: none
  std::filesystem::path wallpaper;  // the same
  std::string look;               // see look_of_settings()
};

std::vector<PersonInfo> find_people(const Config &config);

// Reads the pictures, wallpapers and looks out of the home folders and puts copies into
// `folder`. Done as each user: what is in a home may be a link to anywhere.
void read_homes(std::vector<PersonInfo> &people, const std::filesystem::path &folder, gid_t greeter_group);

}  // namespace nexo
