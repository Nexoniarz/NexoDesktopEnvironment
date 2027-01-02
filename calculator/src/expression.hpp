// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Reads what people write, "2sin(30°) + √2", and calculates it.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "functions.hpp"

namespace nexo {

struct Node {
  enum Kind { Number, Name, Negate, Add, Subtract, Multiply, Divide, Modulo, Power, Percent, Factorial, Degrees, Call };
  Kind kind = Number;
  Real number;
  double quick = 0;  // the same for the graph, which needs it thousands of times
  std::string name;  // of a variable
  const Function *function = nullptr;
  std::vector<std::unique_ptr<Node>> parts;
};

using Variables = std::map<std::string, Real, std::less<>>;

class Expression {
 public:
  // Throws CalcError. With a comma as the decimal point, only ";" is between arguments.
  Expression(std::string_view text, bool comma_is_point);

  const std::string &assigns() const { return assigns_; }  // "a" for "a = 5"
  Real value(const Variables &variables, Angle angle) const;
  // For the graph; what can't be calculated is no number.
  double at(double x, Angle angle) const;
  // Throws if there are names other than x, or what it needs isn't known.
  void check_for_graph() const;

 private:
  std::string assigns_;
  std::unique_ptr<Node> root_;
};

// A name one can give to a variable: letters and digits, no function or constant.
bool may_be_assigned(std::string_view name);

}  // namespace nexo
