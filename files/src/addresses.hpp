// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Addresses of drives in the network, such as "smb://nas/music". No toolkit.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nexo {

struct NetworkDrive {
  std::string address, name;
  bool operator==(const NetworkDrive &) const = default;
};

// The address as we use it, or "" when it isn't one of a kind we know. A
// password in it is left out: it would be kept, and seen by others.
std::string clean_address(const std::string &typed);

// From the fields of a form; "" when the server's name can't be one.
std::string make_address(std::string_view kind, const std::string &server, const std::string &folder,
                         const std::string &user);

// Of a server, without a share: what is there can only be listed.
bool is_server(const std::string &address);

std::string name_of_address(const std::string &address);  // "music on nas"

std::filesystem::path mounts_folder();  // where gvfs has its drives
bool is_remote(const std::filesystem::path &path);  // on one of them: a look there may take long

// gvfs's folders are called "smb-share:server=nas,share=music".
bool is_mount_of(const std::string &folder, const std::string &address);
std::string name_of_mount(const std::string &folder);

std::vector<NetworkDrive> read_network_drives(const std::filesystem::path &file);
std::string network_drives_text(const std::vector<NetworkDrive> &drives);

// What "gio list -u -a standard::display-name,standard::target-uri" prints.
std::vector<NetworkDrive> read_listing(const std::string &text);

}  // namespace nexo
