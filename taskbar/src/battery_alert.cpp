// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "battery_alert.hpp"

#include "i18n.hpp"
#include "notify.hpp"
#include "text.hpp"

namespace nde {

void BatteryAlert::look(const std::vector<Battery> &batteries) {
  for (const Battery &battery : batteries) {
    if (!battery.low || battery.charging) {
      told_.erase(battery.id);
      continue;
    }
    if (!told_.insert(battery.id).second) continue;
    notify(nde::format(_("%s: the battery is nearly empty"), battery_name(battery)), nde::format(_("%d%% are left."), battery.percent),
           "battery-caution", Urgency::Critical);
  }
}

}  // namespace nde
