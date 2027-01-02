// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Waiting for messages, children that end, and the word to quit.
#pragma once

#include <poll.h>

#include <chrono>
#include <string>
#include <vector>

namespace nexo {

struct Quit {};  // thrown when we are told to end; all destructors run on the way

// Once in every process: one that was forked has to ask for its own.
// Throws std::system_error.
void install_signals();

// Waits for one of these, or a child that has ended. Throws Quit.
void wait_for(std::vector<pollfd> &fds);

// Does nothing for that long. Children that end meanwhile are for who comes next. Throws Quit.
void rest(std::chrono::milliseconds time);

void log_line(const std::string &text);

}  // namespace nexo
