// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Finds computers with Windows, and those with Samba and a WS-Discovery
// service, in the local network (WS-Discovery 1.0, the way Windows does it).
// No toolkit; for a thread of its own.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace nexo {

struct Computer {
  std::string address;  // "192.168.1.5"
  std::string name;     // "OFFICE-PC"
  bool operator==(const Computer &) const = default;
};

struct Searching {
  std::string group = "239.255.255.250";  // where all of them listen
  std::uint16_t port = 3702;
  std::chrono::milliseconds patience{1500};  // for their answers
};

// Asks in all networks of this computer. Stops early when told.
std::vector<Computer> find_computers(const std::atomic<bool> &stop, const Searching &where = {});

// Parts of it, for the tests. Texts from the network can be anything.
struct Match {
  std::string id;    // "urn:uuid:..."
  std::string path;  // on its web server: "/uuid"
  std::uint16_t port = 0;
};
// Of an answer that came from `sender`: only its own addresses count, or one
// computer could make us ask another. An empty id if there is none.
Match read_match(const std::string &text, const std::string &sender);
std::string read_computer_name(const std::string &text);

}  // namespace nexo
