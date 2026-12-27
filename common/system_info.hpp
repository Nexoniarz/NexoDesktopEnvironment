// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What computer this is and which system runs on it. What can't be found out is
// empty or 0: it differs from system to system.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct SystemInfo {
  std::string name;      // "NixOS 26.11 (Zokor)"
  std::string build;     // of systems that are always new
  std::string home;      // where one finds out more
  std::string logo;      // an icon's name
  std::string kernel;    // "Linux 7.4.0"
  std::string machine;   // "x86_64"
  std::string host;      // the computer's own name
};
SystemInfo read_system();

struct GraphicsCard {
  std::string name;
  std::uint64_t memory = 0;  // bytes of its own
};

struct HardwareInfo {
  std::string model;      // "Gigabyte B550 AORUS ELITE"
  std::string processor;  // without marketing
  int threads = 0;        // that run at the same time
  std::uint64_t memory = 0;
  std::uint64_t disk = 0, disk_free = 0;  // where the system is
  std::vector<GraphicsCard> graphics;     // by the kernel; Vulkan may know more
};
HardwareInfo read_hardware();

// The value of this name in an os-release(5) file.
std::string os_release_value(const std::string &text, std::string_view name);
// "AMD Ryzen 7 5700G with Radeon Graphics" → "AMD Ryzen 7 5700G"
std::string plain_processor_name(std::string name);
// "Intel(R) UHD Graphics 620 (KBL GT2)" → "Intel UHD Graphics 620"
std::string plain_graphics_name(std::string name);
// "44.9 GiB", in the locale's way
// "1.4 GiB", or in thousands "1.5 GB".
std::string size_text(std::uint64_t bytes, bool thousands = false);

// Vulkan's drivers know the names and the memory, but take their time and may
// even crash. So a process of its own writes a line "bytes<TAB>name" for each
// card, and this one reads them; empty if there is no answer in a few seconds.
// `program --graphics-cards` has to call print_graphics_cards().
int print_graphics_cards();
std::vector<GraphicsCard> ask_graphics_cards(const std::string &program);
// Those lines.
std::vector<GraphicsCard> parse_graphics_cards(const std::string &text);

}  // namespace nde
