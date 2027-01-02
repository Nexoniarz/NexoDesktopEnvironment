// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Dates and times as people here write them.
#pragma once

#include <ctime>
#include <string>

namespace nde {

// With a format of strftime(3), which may be a translated one.
std::string format_time(const char *format, const std::tm &time);

// Whether people here write 3:00 PM or 15:00.
bool twelve_hours();

}  // namespace nde
