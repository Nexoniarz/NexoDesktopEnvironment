// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Units, and the amounts of one in all the others.
#pragma once

#include <span>

#include "real.hpp"

namespace nexo {

struct Unit {
  const char *name;    // in English, for gettext
  const char *symbol;  // the same everywhere
  const char *factor;  // of the first unit of its kind, exactly: "above" or "above/below"
  const char *zero = "0";  // where it starts, in the first unit: 0 °C is 273.15 K
};

struct UnitKind {
  const char *id;    // for the file with the options
  const char *name;
  std::span<const Unit> units;
};

std::span<const UnitKind> unit_kinds();
Real convert(const Real &amount, const Unit &from, const Unit &to);

}  // namespace nexo
