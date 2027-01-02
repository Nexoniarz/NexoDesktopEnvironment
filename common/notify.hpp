// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Notifications from the parts of the desktop themselves.
#pragma once

#include <string>

namespace nde {

enum class Urgency : unsigned char { Normal = 1, Critical = 2 };  // as the specification counts them

void notify(const std::string &title, const std::string &body, const char *icon, Urgency urgency = Urgency::Normal);

}  // namespace nde
