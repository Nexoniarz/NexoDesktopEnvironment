// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Networks and Bluetooth devices as people see them, the same in the quick
// settings and in the settings program.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "bluetooth.hpp"
#include "command.hpp"
#include "network.hpp"
#include "sound.hpp"

class N_Group;

namespace nde {

// The names of icons for what is the case now.
std::string network_icon(const Network &network);
std::string sound_icon(const Sound::State &sound);
std::string network_text(const Network &network);

struct ListRow {
  std::string name, state;
  std::string icon;
  bool lit = false;
  std::function<void()> press;
  std::function<void(const std::string &)> password;  // set: asks for one, below it
  std::function<void()> forget = nullptr;  // set: there is a key for that at its end
  std::function<void()> more = nullptr;    // set: a key beside that one for its options
  std::string forget_hint = {};  // instead of "Forget"
  std::string hint = {};         // all of it, where the line is too short
  std::string spare_icon = "network-wireless-symbolic";
  int least = 8;  // letters of the password; WPA's fewest, as nobody has fewer with WPA3
};

// `can_forget` in the settings: then devices and networks can be forgotten there.
std::vector<ListRow> device_rows(Bluetooth &bluetooth, bool can_forget = false);

// The list of networks, where one may be asking for its password.
class NetworkRows {
 public:
  // `changed` when the rows are others; `more` for a network that needs more
  // than a password, if there is something for it.
  NetworkRows(Network &network, std::function<void()> changed, std::function<void(const WifiNetwork &)> more)
      : network_(network), changed_(std::move(changed)), more_(std::move(more)) {}

  std::vector<ListRow> rows(bool can_forget = false);
  bool asking() const { return !asking_.empty(); }
  void stop_asking() { asking_.clear(); }

 private:
  void press(const WifiNetwork &network);
  void join(const std::string &name, const std::string &password);

  Network &network_;
  std::function<void()> changed_;
  std::function<void(const WifiNetwork &)> more_;
  std::string asking_;  // the network whose password is being typed
};

// The list of VPNs. NetworkManager's own program starts them, as it asks what
// the kind of VPN wants to know.
class VpnRows {
 public:
  VpnRows(Network &network, std::function<void()> changed) : network_(network), changed_(std::move(changed)) {}

  std::vector<ListRow> rows(bool can_forget = false);
  bool asking() const { return !question_.empty(); }
  void stop_asking();

 private:
  void start(const Vpn &vpn);

  Network &network_;
  std::function<void()> changed_;
  std::string in_question_, failed_;  // the UUID of the one that is being started, and that didn't
  std::string question_;              // what it wants to know
  std::unique_ptr<Command> starting_;
};

// Adds the rows to the current group; `nothing` is shown when there are none.
void add_list(int x, int y, int w, int h, const std::vector<ListRow> &rows, const char *nothing,
              int scrolled);
// How high a list is that shows all of its rows, or the text that there are none.
int list_height(const std::vector<ListRow> &rows);
// How far down the list in this group is.
int list_position(const N_Group &group);

}  // namespace nde
