// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is mounted, as the system says. No toolkit in here.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct Mount {
  std::string source;  // a device; of an encrypted folder the one with the encrypted files
  std::string place;
  std::string type;  // "btrfs", "fuse.gocryptfs"
  std::vector<std::string> options;
  bool operator==(const Mount &) const = default;
};

std::vector<Mount> read_mounts();  // empty where the system has no way to ask that we know

// Folders that a person has mounted with a program, such as gocryptfs, sshfs or rclone. Not what
// programs mount for themselves, such as AppImages, portals and the drives of gvfs.
std::vector<Mount> folders_of_people(const std::vector<Mount> &all, uid_t user, const std::filesystem::path &runtime);
bool is_encrypted_type(std::string_view type);  // its files are kept encrypted
bool is_far_type(std::string_view type);        // they are on another computer, where a look may take long
std::string short_type(std::string_view type);  // "gocryptfs"

}  // namespace nde
