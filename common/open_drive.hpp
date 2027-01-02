// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Opening a disk as the user sees it: with a question for the passphrase if it
// is encrypted, and a message if it doesn't work.
#pragma once

#include <functional>
#include <string>

#include "drives.hpp"

namespace nde {

// `done` gets where it is now, or nothing when the user has thought better of
// it or has been told what is wrong. `program` is the name for the window manager.
void open_drive(Drives &drives, const Drive &drive, const char *program, std::function<void(const std::string &place)> done);

}  // namespace nde
