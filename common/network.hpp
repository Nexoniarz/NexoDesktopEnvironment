// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Wi-Fi and the network in use, through NetworkManager.
#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

enum class Security { Open, Password, Other };  // Other: more than a password is needed

struct WifiNetwork {
  std::string name;         // the SSID; any bytes
  std::string point, saved; // paths of the best access point, and of the saved connection
  int strength = 0;         // percent
  Security security = Security::Open;
  bool sae = false;         // WPA3 only
  bool in_use = false;
};

// A network card, with or without a cable.
struct NetworkCard {
  std::string path, interface, hardware_address;
  bool wifi = false, connected = false;
  bool plugged = true;                      // a cable is in it
  int megabits = 0;                         // a second; 0: not known
  std::vector<std::string> addresses, dns;  // IPv4 first
  std::string gateway;
};

class Network {
 public:
  enum class Link { Off, Connecting, Wired, Wifi };

  explicit Network(std::function<void()> changed);

  bool available() const;  // NetworkManager runs
  bool has_wifi() const { return !wifi_.empty(); }
  bool wifi_on() const;
  Link link() const;
  std::string wifi_name() const;  // of the network in use or being joined
  int strength() const;
  // The one in use first, then the saved ones, then by strength.
  std::vector<WifiNetwork> networks() const;
  std::vector<NetworkCard> cards() const;
  const std::string &failed() const { return failed_; }  // the last one that couldn't be joined

  void set_wifi(bool on);
  void scan();
  void join(const WifiNetwork &network, const std::string &password);
  void leave();
  void forget(const WifiNetwork &network);  // with its password
  void use(const NetworkCard &card, bool on);

 private:
  void refresh();
  void ask_name(const std::string &connection);
  void on_device_state(std::int64_t state);

  std::function<void()> changed_;
  std::string wifi_;                           // the path of the Wi-Fi device
  std::map<std::string, std::string> saved_;   // connections and the SSIDs they are for
  std::set<std::string> asked_;
  std::string joining_, added_, failed_;       // an SSID, our new connection, an SSID
  ObjectTree tree_;
};

}  // namespace nde
