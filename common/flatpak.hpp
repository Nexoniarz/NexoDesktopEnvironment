// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Programs from Flatpak: what the tool tells about them, and how to ask it.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct StoreProgram {
  std::string id, name, about, version, branch, remote;
  bool operator==(const StoreProgram &) const = default;
};

bool has_flatpak();  // the tool is installed

// Whether it can be one; others never become arguments.
bool is_flatpak_id(std::string_view text);

std::vector<std::string> flatpak_search(const std::string &wanted);
std::vector<std::string> flatpak_details(const StoreProgram &program, bool installed);
std::vector<std::string> flatpak_install(const StoreProgram &program);
std::vector<std::string> flatpak_remove(const std::string &id);

// From the answers of the first two. Lines that make no sense are left out.
std::vector<StoreProgram> read_store(std::string_view answer);
std::map<std::string, std::string> read_store_details(std::string_view answer);  // "Version" → "51.1"

// The file with its icon, which Flatpak has from the remote; empty without one.
std::string store_icon(const StoreProgram &program);

}  // namespace nde
