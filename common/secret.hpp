// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <cstddef>
#include <string>

namespace nde {

// Overwrites it, so that a password doesn't stay in memory.
inline void wipe(std::string &secret) noexcept {
  // Through volatile, or the compiler would leave it out as nobody reads it again.
  secret.resize(secret.capacity());
  volatile char *at = secret.data();
  for (std::size_t i = 0; i < secret.size(); ++i) at[i] = 0;
  secret.clear();
}

}  // namespace nde
