// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <cstdint>
#include <string>

namespace nde {

// "44.9 GiB", or in thousands "48.2 GB"; in the locale's way
std::string size_text(std::uint64_t bytes, bool thousands = false);

// "3,412,345", with what the locale has between the thousands.
std::string grouped(std::uint64_t number);

}  // namespace nde
