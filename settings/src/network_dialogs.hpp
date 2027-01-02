// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What is asked in windows of their own about networks.
#pragma once

#include <optional>
#include <string>

#include "network.hpp"

namespace nexo {

// `known`: a network of the list; nullptr for a hidden one. nullopt: never mind.
std::optional<nde::WifiLogin> ask_wifi_login(const nde::WifiNetwork *known);

// The addresses of a connection, as they are typed; all IPv4.
struct FixedAddress {
  bool fixed = false;
  std::string address;  // with its network: "192.168.1.5/24"
  std::string gateway;
  std::string dns;  // several with commas; may be there when the address isn't fixed
};

std::optional<FixedAddress> ask_address(const std::string &title, FixedAddress now);

// Whether NetworkManager can take it.
bool good_address(const std::string &text);  // "192.168.1.5/24"
bool good_ip(const std::string &text);

}  // namespace nexo
