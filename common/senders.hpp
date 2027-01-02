// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Programs that send notifications, and those whose notifications are switched off.
#pragma once

#include <set>
#include <string>
#include <vector>

namespace nde {

struct Sender {
  std::string key;   // the name of its desktop entry without the ending, or else what it calls itself
  std::string name;  // for people
  bool operator==(const Sender &) const = default;
};

// The key for what a notification says about its program; empty if that is nothing.
std::string sender_key(const std::string &desktop_entry, const std::string &app_name);

// As one setting: "org.kde.kate;My%20program".
std::set<std::string> read_muted(const std::string &text);
std::string muted_text(const std::set<std::string> &keys);

// Those that have sent any, the newest last. nexo-notify writes them down for the settings.
std::vector<Sender> read_senders();
bool save_senders(const std::vector<Sender> &senders);

}  // namespace nde
