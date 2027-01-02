// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the keys of controllers do: profiles, and which one each controller has.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "pad.hpp"

namespace nde {

// What a key can do. Besides those of kPadActions: "keys:Ctrl+C" and "run:program argument".
struct PadAction {
  std::string_view id;
  const char *label;  // to be translated
  std::string_view keys;  // that are pressed for it; "" if it is done in another way
};
const std::vector<PadAction> &pad_actions();
std::string pad_action_label(const std::string &action);
constexpr std::string_view kPadKeysAction = "keys:", kPadRunAction = "run:";

struct PadProfile {
  std::string name;
  std::map<PadKey, std::string> actions;
  int speed = 100, scrolling = 100;  // percent
  int dead = 15;                     // how far a stick has to be moved to count, in percent
  bool swapped = false;              // the right stick moves the pointer
  bool operator==(const PadProfile &) const = default;
  std::string action(PadKey key) const;  // "nothing" if there is none
};

// The ones to begin with. Their names are kept in the file, so they aren't translated there.
PadProfile standard_profile();
PadProfile media_profile();
std::string profile_label(const PadProfile &profile);

struct PadChoice {
  std::string profile;
  bool mouse_at_once = false;  // is a mouse when it is connected
  bool operator==(const PadChoice &) const = default;
};

class PadSettings {
 public:
  std::vector<PadProfile> profiles{standard_profile(), media_profile()};
  std::map<std::string, PadChoice> pads;  // by their id
  bool home = true;                       // the key Home is ours

  bool load(const std::filesystem::path &file);  // false if there is none: as at the beginning
  bool save(const std::filesystem::path &file) const;
  PadProfile *find(const std::string &name);
  const PadProfile &profile_of(const std::string &pad) const;  // the first one without a choice
  std::string free_name(const std::string &wanted) const;      // one that no profile has
  void remove(const std::string &name);                        // never the last one
};

}  // namespace nde
