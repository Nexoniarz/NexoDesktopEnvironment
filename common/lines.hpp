// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Configuration files with lines "name=value".
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace nde {

// False if there is no such file. Comments and lines without "=" are skipped.
bool read_lines(const std::filesystem::path &file,
                const std::function<void(std::string_view name, const std::string &value)> &set);

// First beside it, then in its place: never half a file.
bool write_file(const std::filesystem::path &file, const std::string &text);

// In the "nexo" folder of the user's configuration.
std::filesystem::path config_file(const char *name);

}  // namespace nde
