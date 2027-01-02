// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The X resources: settings of programs as text on the root window, one in each
// line: "name:\tvalue".
#pragma once

#include <optional>
#include <string>

namespace nde {

std::optional<std::string> resource(const std::string &text, const std::string &name);
// nullopt takes it out.
std::string with_resource(const std::string &text, const std::string &name, const std::optional<std::string> &value);

// How large programs draw, in percent: 100 is 96 dots an inch (Xft.dpi).
int scale_of_resources(const std::string &text);
std::string with_scale(const std::string &text, int percent);

}  // namespace nde
