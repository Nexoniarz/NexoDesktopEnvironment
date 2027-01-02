// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Says once that a battery is nearly empty, with a notification.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "batteries.hpp"

namespace nde {

class BatteryAlert {
 public:
  void look(const std::vector<Battery> &batteries);

 private:
  std::set<std::string> told_;  // their IDs, until they are charged again
};

}  // namespace nde
