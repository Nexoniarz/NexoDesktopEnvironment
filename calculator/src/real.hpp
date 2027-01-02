// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Decimal numbers with far more digits than are shown, so that 0.1 + 0.2 is 0.3.
#pragma once

#include <mpdecimal.h>

#include <compare>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace nexo {

enum class Problem { Syntax, UnknownName, Arguments, DivisionByZero, OutOfDomain, TooLarge, WholeNumbersOnly, TooDeep };

// Thrown by everything here that calculates.
struct CalcError {
  Problem problem;
  std::string name;    // the function or variable it is about
  std::size_t at = 0;  // in the text, for Syntax
};

class Real {
 public:
  static constexpr int kShown = 32;     // digits people see
  static constexpr int kKept = 50;      // of what can't be exact
  static constexpr int kWorking = 80;   // while calculating, so kKept are right

  Real(std::int64_t value = 0);  // NOLINT(google-explicit-constructor): a number is a number
  explicit Real(std::string_view digits);  // "1.5e3"; throws Syntax
  Real(const Real &other);
  Real(Real &&other) noexcept = default;
  Real &operator=(const Real &other);
  Real &operator=(Real &&other) noexcept = default;
  ~Real() = default;

  static const Real &pi();
  static const Real &e();

  // False after something like 1/3 or a sine.
  bool exact() const { return exact_; }
  bool whole() const { return mpd_isinteger(value_.get()) != 0; }
  bool zero() const { return mpd_iszero(value_.get()) != 0; }
  bool negative() const { return mpd_isnegative(value_.get()) != 0 && !zero(); }
  int magnitude() const;  // the power of ten of the first digit
  std::optional<std::int64_t> small_whole() const;  // if it is whole and fits
  double plain() const;

  // "12345.678" or "1.5e40", with this for the point.
  std::string text(char point = '.', int digits = kShown) const;

  Real operator-() const;
  friend Real operator+(const Real &a, const Real &b);
  friend Real operator-(const Real &a, const Real &b);
  friend Real operator*(const Real &a, const Real &b);
  friend Real operator/(const Real &a, const Real &b);
  friend int compare(const Real &a, const Real &b);
  friend bool operator==(const Real &a, const Real &b) { return compare(a, b) == 0; }
  friend std::strong_ordering operator<=>(const Real &a, const Real &b) { return compare(a, b) <=> 0; }

  friend Real remainder(const Real &a, const Real &b);  // has the sign of b, as in mathematics
  friend Real power(const Real &a, const Real &b);
  friend Real square_root(const Real &a);
  friend Real exponential(const Real &a);
  friend Real natural_logarithm(const Real &a);
  friend Real decimal_logarithm(const Real &a);
  friend Real floor(const Real &a);
  friend Real rounded(const Real &a, int digits);  // after the point, half away from zero
  friend Real kept(const Real &a);  // kKept digits, unless it is exact: takes away what working digits got wrong

 private:
  struct Free {
    void operator()(mpd_t *value) const { mpd_del(value); }
  };
  using Pointer = std::unique_ptr<mpd_t, Free>;
  static Pointer make();
  template <class Work, class... Numbers>
  static Real calculate(Work work, const Numbers &...numbers);

  Pointer value_;
  bool exact_ = true;
};

// Declared here too, or they would only be found with a Real among the arguments.
Real remainder(const Real &a, const Real &b);
Real power(const Real &a, const Real &b);
Real square_root(const Real &a);
Real exponential(const Real &a);
Real natural_logarithm(const Real &a);
Real decimal_logarithm(const Real &a);
Real floor(const Real &a);
Real rounded(const Real &a, int digits);
Real kept(const Real &a);
Real absolute(const Real &a);

// As a fraction with a denominator up to 10000; none for whole numbers and what isn't one.
struct Fraction {
  std::int64_t above = 0, below = 1;
};
std::optional<Fraction> as_fraction(const Real &value);

}  // namespace nexo
