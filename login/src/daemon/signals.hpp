// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Waiting for messages, children that end, and the word to quit.
#pragma once

#include <poll.h>

#include <string>
#include <vector>

namespace nexo {

struct Quit {};  // thrown when we are told to end; all destructors run on the way

// Once in every process: one that was forked has to ask for its own.
// Throws std::system_error.
void install_signals();

// Waits for one of these, or a child that has ended. Throws Quit.
void wait_for(std::vector<pollfd> &fds);

void log_line(const std::string &text);

}  // namespace nexo
