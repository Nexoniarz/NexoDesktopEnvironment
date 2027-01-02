// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The functions of the calculator, each for exact numbers and for the graph.
#pragma once

#include <span>
#include <string_view>

#include "real.hpp"

namespace nexo {

enum class Angle { Degrees, Radians, Gradians };

struct Function {
  static constexpr int kAny = 64;  // arguments
  std::string_view name;
  int least, most;  // arguments
  Real (*real)(std::span<const Real>, Angle);
  double (*plain)(std::span<const double>, Angle);
};

const Function *find_function(std::string_view name);
std::span<const Function> all_functions();

Real factorial(const Real &a);
double factorial(double a);

}  // namespace nexo
