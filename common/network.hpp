// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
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

// What it takes to join a network that isn't in the list, or needs more than a password.
struct WifiLogin {
  enum class Kind { Open, Password, Sae, Company };  // Company: each user has a password
  enum class Trust { System, File, Nobody };         // whose word that the server is the right one
  std::string name;
  bool hidden = false;  // it doesn't tell its name, so we have to
  Kind kind = Kind::Password;
  std::string password;
  std::string user;      // the rest is for Kind::Company
  bool ttls = false;     // TTLS with PAP; otherwise PEAP with MSCHAPv2
  Trust trust = Trust::System;
  std::string authority;  // the certificate's file, for Trust::File
  std::string server;     // the name that the server has to have; empty: any
};

struct Vpn {
  std::string name, uuid;
  std::string path, active;  // of the connection, and of it as it is in use
  bool on = false, connecting = false;
};

// A network card, with or without a cable.
struct NetworkCard {
  std::string path, interface, hardware_address;
  bool wifi = false, connected = false;
  bool plugged = true;                      // a cable is in it
  int megabits = 0;                         // a second; 0: not known
  std::vector<std::string> addresses, dns;  // IPv4 first
  std::string gateway;
  std::string connection;  // the UUID of the one in use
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
  std::vector<Vpn> vpns() const;
  const std::string &failed() const { return failed_; }  // the last one that couldn't be joined

  void set_wifi(bool on);
  void scan();
  void join(const WifiNetwork &network, const std::string &password);
  void join(const WifiLogin &login);
  void leave();
  void stop(const Vpn &vpn);  // NetworkRows starts it, as it may ask something
  void forget(const Vpn &vpn);
  void forget(const WifiNetwork &network);  // with its password
  void use(const NetworkCard &card, bool on);

 private:
  void refresh();
  struct Saved {
    std::string type, name, uuid;
    std::string ssid;  // of Wi-Fi
  };
  void ask_name(const std::string &connection);
  void on_device_state(std::int64_t state);

  std::function<void()> changed_;
  std::string wifi_;                           // the path of the Wi-Fi device
  std::map<std::string, Saved> saved_;         // connections, by their paths
  std::set<std::string> asked_;
  std::string joining_, added_, failed_;       // an SSID, our new connection, an SSID
  ObjectTree tree_;
};

}  // namespace nde
