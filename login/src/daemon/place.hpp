// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// One terminal with a login screen, and then with the session of whoever has
// logged in there. Each runs in a process of its own, so that several people
// can be logged in and one that hangs is no trouble to the others.
#pragma once

#include <string_view>

#include "channel.hpp"
#include "config.hpp"

namespace nexo {

// To the supervisor: this user ID is in. Back: a session may begin, or there is one already.
constexpr std::string_view kIn = "in", kElsewhere = "elsewhere";

// How the process of a place ends.
enum class PlaceEnd : int {
  Seen = 0,      // somebody was looking at it: they want to see a login screen
  Failed = 1,
  Unseen = 2,    // nobody will miss it
  NoServer = 3,  // the X server didn't start; perhaps the graphics card isn't ready yet
};

// Until the session has ended, or nobody can log in here. With `automatic`,
// the user of config.auto_login comes in without a login screen. Throws Quit.
PlaceEnd run_place(const Config &config, bool automatic, Channel supervisor);

}  // namespace nexo
