// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Whole numbers as computers have them, in bases 2, 8, 10 and 16.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "real.hpp"  // CalcError

namespace nexo {

struct Word {
  int bits = 64;  // 8, 16, 32 or 64
  std::uint64_t mask() const { return bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1; }
  std::int64_t with_sign(std::uint64_t value) const;  // in two's complement
};

// "0xFF & ~3 << 2" with C's precedence; also and, or, xor, not, mod. Digits without
// a prefix (0x, 0o, 0b, 0d) are in `base`. `ans` is the last result. Throws CalcError.
std::uint64_t calculate_bits(std::string_view text, int base, Word word, std::uint64_t ans);

// In groups of four digits (three in base 10, and with the sign); "" between them for copying.
std::string bits_text(std::uint64_t value, int base, Word word, std::string_view between = "");

}  // namespace nexo
