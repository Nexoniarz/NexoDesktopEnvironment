// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace nde {

// Text from a program, made safe to show: valid length, without control
// characters (line breaks stay) and without markup, which some programs send
// although we don't offer it. Unknown tags are text, such as "a < b".
std::string plain_text(std::string_view text);

// Cuts text at the end of a word and adds "…" until `fits` agrees.
std::string shorten(const std::string &text, const std::function<bool(const std::string &)> &fits);

// The path in a file:// URI or a plain absolute path; empty for anything else.
std::string local_path(std::string_view uri);

}  // namespace nde
