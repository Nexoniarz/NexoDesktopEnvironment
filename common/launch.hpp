// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <string>
#include <vector>

namespace nde {

// Starts a program that outlives us. Returns 0, or the errno of what failed,
// such as ENOENT when there is no such program.
int launch(const std::vector<std::string> &command, const std::string &folder);

}  // namespace nde
