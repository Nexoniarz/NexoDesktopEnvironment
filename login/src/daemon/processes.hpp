// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#pragma once

#include <sys/types.h>

#include <filesystem>
#include <string>
#include <vector>

namespace nexo {

// For execv(), valid as long as the words are.
std::vector<char *> pointers(std::vector<std::string> &words);

// In a new process, before another program runs in it: we block signals.
void default_signals() noexcept;

// Asks it to end, and insists after some seconds. Sets the ID to -1.
void stop_process(pid_t &pid) noexcept;

// Becomes this user for good. False if anything of that didn't work.
bool become(const std::string &name, uid_t user, gid_t group) noexcept;

// The same with the other groups as they are, which PAM may have added to.
bool drop_to(uid_t user, gid_t group) noexcept;

// fork() whose child has the usual signals from its first moment. With ours, a
// signal for a new child would be taken for one that ends the login manager.
pid_t fork_plain() noexcept;

}  // namespace nexo
