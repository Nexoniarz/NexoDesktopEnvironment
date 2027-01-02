// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The way from a locked screen to nexo-login: a session asks for the login
// screen there, and hears when its user has given the password at that one.
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <optional>
#include <string_view>

#include "channel.hpp"

namespace nexo {

// From the session: another user wants to log in; this screen is locked.
constexpr std::string_view kSwitch = "switch", kLocked = "locked";
// To the session: its user is back and has given the password.
constexpr std::string_view kUnlock = "unlock";

// Takes connections of everybody; who they are is for peer_of() to say.
// Throws std::system_error.
Channel open_door(const std::filesystem::path &file);
// The next one that waits at the door; not open if there is none. It never blocks.
Channel let_in(const Channel &door);

// To the nexo-login that runs as root; not open if there is none.
Channel knock();

// Who is at the other end, as the kernel knows it.
std::optional<uid_t> peer_of(int fd);

}  // namespace nexo
