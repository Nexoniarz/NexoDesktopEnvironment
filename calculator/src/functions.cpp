// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "functions.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>
#include <random>

namespace nexo {

namespace {

using Reals = std::span<const Real>;
using Plains = std::span<const double>;

[[noreturn]] void fail(Problem problem) { throw CalcError{problem, {}}; }

// So small that x and sin x are the same in all digits we keep.
constexpr int kTiny = -(Real::kKept / 2 + 1);

const Real &full_turn(Angle angle) {
  static const Real degrees = 360, gradians = 400, radians = Real::pi() * 2;
  return angle == Angle::Degrees ? degrees : angle == Angle::Gradians ? gradians : radians;
}

Real from_radians(const Real &a, Angle angle) { return angle == Angle::Radians ? kept(a) : kept(a * full_turn(angle) / full_turn(Angle::Radians)); }

// The series of the sine (first = 1) and the cosine (first = 0), for up to an eighth of a turn or so.
Real series(const Real &x, int first, int sign) {
  Real term = first == 1 ? x : Real(1), sum = term;
  const Real square = x * x;
  for (int n = first + 1; !term.zero() && term.magnitude() > sum.magnitude() - Real::kWorking; n += 2) {
    term = term * square / Real(static_cast<std::int64_t>(n) * (n + 1)) * Real(sign);
    sum = sum + term;
  }
  return sum;
}

struct SineCosine {
  Real sine, cosine;
};

SineCosine sine_cosine(const Real &x, Angle angle) {
  constexpr int kLargest = 25;  // beyond that the digits we keep don't say where in the turn it is
  if (x.magnitude() > kLargest) fail(Problem::TooLarge);
  const Real quarter = full_turn(angle) / 4;
  const Real quarters = floor(x / quarter + Real("0.5"));
  Real rest = x - quarters * quarter;  // from the nearest quarter; exact for degrees
  if (angle != Angle::Radians) rest = rest * full_turn(Angle::Radians) / full_turn(angle);
  Real s = kept(series(rest, 1, -1)), c = kept(series(rest, 0, -1));
  switch (*remainder(quarters, 4).small_whole()) {
    case 0: return {s, c};
    case 1: return {c, -s};
    case 2: return {-s, -c};
    default: return {-c, s};
  }
}

Real arc_tangent(Real x) {
  if (x.negative()) return -arc_tangent(-x);
  if (Real(1) < x) return Real::pi() / 2 - arc_tangent(Real(1) / x);
  constexpr int kHalvings = 3;
  for (int i = 0; i < kHalvings; ++i) x = x / (Real(1) + square_root(Real(1) + x * x));
  Real power_of_x = x, sum = x;
  const Real square = x * x;
  for (int n = 3; !power_of_x.zero() && power_of_x.magnitude() > sum.magnitude() - Real::kWorking; n += 2) {
    power_of_x = -(power_of_x * square);
    sum = sum + power_of_x / Real(n);
  }
  return sum * Real(1 << kHalvings);
}

Real arc_sine(const Real &x) {
  if (Real(1) < absolute(x)) fail(Problem::OutOfDomain);
  if (absolute(x) == Real(1)) return Real::pi() / Real(x.negative() ? -2 : 2);
  return arc_tangent(x / square_root((Real(1) - x) * (Real(1) + x)));
}

Real divided(const Real &a, const Real &b) {
  if (b.zero()) fail(Problem::OutOfDomain);  // a tangent of 90°, not a division somebody wrote
  return kept(a / b);
}

Real hyperbolic_sine(const Real &x) {
  if (x.magnitude() < 0) return kept(series(x, 1, 1));
  return kept((exponential(x) - exponential(-x)) / 2);
}
Real hyperbolic_cosine(const Real &x) { return kept((exponential(x) + exponential(-x)) / 2); }

// Without the working digits that natural_logarithm() has cut off.
Real area_tangent(const Real &x) {
  if (!(absolute(x) < Real(1))) fail(Problem::OutOfDomain);
  if (x.zero() || x.magnitude() < kTiny) return x;
  if (x.magnitude() < -1) {  // the logarithm of nearly 1 has few digits: the series
    Real power_of_x = x, sum = x;
    const Real square = x * x;
    for (int n = 3; power_of_x.magnitude() > sum.magnitude() - Real::kWorking; n += 2) {
      power_of_x = power_of_x * square;
      sum = sum + power_of_x / Real(n);
    }
    return kept(sum);
  }
  return kept(natural_logarithm((Real(1) + x) / (Real(1) - x)) / 2);
}
Real area_sine(const Real &x) {
  if (x.negative()) return -area_sine(-x);
  if (x.magnitude() < 0) return area_tangent(x / square_root(Real(1) + x * x));
  return natural_logarithm(x + square_root(x * x + 1));
}

Real root(const Real &x, const Real &n) {
  if (n.zero()) fail(Problem::DivisionByZero);
  const bool odd = n.whole() && !remainder(n, 2).zero();
  if (x.negative()) {
    if (!odd) fail(Problem::OutOfDomain);
    return -root(-x, n);
  }
  const Real out = power(x, Real(1) / n);
  // The third root of 27 is 3, not nearly 3.
  const Real near = rounded(out, 0);
  return n.whole() && n.magnitude() < 3 && x.exact() && !n.negative() && power(near, n) == x ? near : out;
}

std::int64_t whole_number(const Real &a, std::int64_t least, std::int64_t most) {
  if (!a.whole()) fail(Problem::WholeNumbersOnly);
  const std::optional<std::int64_t> value = a.small_whole();
  if (!value || *value > most) fail(Problem::TooLarge);
  if (*value < least) fail(Problem::OutOfDomain);
  return *value;
}

constexpr std::int64_t kMostFactors = 25'000;  // the factorial of more has over 100000 digits

// n (n-1) … (n-k+1)
Real falling(const Real &n, std::int64_t k) {
  Real out = 1;
  for (std::int64_t i = 0; i < k && !out.zero(); ++i) out = out * (n - Real(i));
  return kept(out);
}

Real choose(const Real &n, const Real &of) {
  constexpr std::int64_t kMost = 1'000'000'000'000;
  const std::int64_t all = whole_number(n, 0, kMost), wanted = whole_number(of, 0, kMost);
  if (wanted > all) return 0;
  const std::int64_t k = std::min(wanted, all - wanted);
  if (k > kMostFactors) fail(Problem::TooLarge);
  Real out = 1;
  for (std::int64_t i = 1; i <= k; ++i) out = out * Real(all - k + i) / Real(i);  // whole after each step
  return kept(out);
}

Real common_divisor(Real a, Real b) {
  if (!a.whole() || !b.whole()) fail(Problem::WholeNumbersOnly);
  a = absolute(a), b = absolute(b);
  while (!b.zero()) {
    Real rest = remainder(a, b);
    a = std::move(b);
    b = std::move(rest);
  }
  return a;
}

Real sum_of(Reals a) {
  Real sum;
  for (const Real &x : a) sum = sum + x;
  return sum;
}

double in_radians(double a, Angle angle) {
  constexpr double kHalfDegrees = 180, kHalfGradians = 200;
  return angle == Angle::Radians ? a : a * std::numbers::pi / (angle == Angle::Degrees ? kHalfDegrees : kHalfGradians);
}
double out_of_radians(double a, Angle angle) { return a / in_radians(1, angle); }

Real random_number() {
  thread_local std::mt19937_64 source{std::random_device{}()};
  constexpr std::int64_t kParts = 1'000'000'000'000'000;
  return Real(std::uniform_int_distribution<std::int64_t>(0, kParts - 1)(source)) / Real(kParts);
}

double divisor(double a, double b) {
  a = std::abs(a), b = std::abs(b);
  constexpr double kExact = 9e15;  // beyond, the remainders would only be noise
  if (a != std::floor(a) || b != std::floor(b) || !(a < kExact) || !(b < kExact)) return std::nan("");
  while (b != 0) a = std::exchange(b, std::fmod(a, b));
  return a;
}

#define REAL []([[maybe_unused]] Reals a, [[maybe_unused]] Angle angle) -> Real
#define PLAIN []([[maybe_unused]] Plains a, [[maybe_unused]] Angle angle) -> double

constexpr Function kFunctions[] = {
    {"sin", 1, 1, REAL { return sine_cosine(a[0], angle).sine; }, PLAIN { return std::sin(in_radians(a[0], angle)); }},
    {"cos", 1, 1, REAL { return sine_cosine(a[0], angle).cosine; }, PLAIN { return std::cos(in_radians(a[0], angle)); }},
    {"tan", 1, 1, REAL { const SineCosine s = sine_cosine(a[0], angle); return divided(s.sine, s.cosine); },
     PLAIN { return std::tan(in_radians(a[0], angle)); }},
    {"cot", 1, 1, REAL { const SineCosine s = sine_cosine(a[0], angle); return divided(s.cosine, s.sine); },
     PLAIN { return 1 / std::tan(in_radians(a[0], angle)); }},
    {"sec", 1, 1, REAL { return divided(1, sine_cosine(a[0], angle).cosine); }, PLAIN { return 1 / std::cos(in_radians(a[0], angle)); }},
    {"csc", 1, 1, REAL { return divided(1, sine_cosine(a[0], angle).sine); }, PLAIN { return 1 / std::sin(in_radians(a[0], angle)); }},
    {"asin", 1, 1, REAL { return from_radians(arc_sine(a[0]), angle); }, PLAIN { return out_of_radians(std::asin(a[0]), angle); }},
    {"acos", 1, 1, REAL { return from_radians(Real::pi() / 2 - arc_sine(a[0]), angle); },
     PLAIN { return out_of_radians(std::acos(a[0]), angle); }},
    {"atan", 1, 1, REAL { return from_radians(arc_tangent(a[0]), angle); }, PLAIN { return out_of_radians(std::atan(a[0]), angle); }},
    {"acot", 1, 1, REAL { return from_radians(Real::pi() / 2 - arc_tangent(a[0]), angle); },
     PLAIN { return out_of_radians(std::numbers::pi / 2 - std::atan(a[0]), angle); }},
    {"sinh", 1, 1, REAL { return hyperbolic_sine(a[0]); }, PLAIN { return std::sinh(a[0]); }},
    {"cosh", 1, 1, REAL { return hyperbolic_cosine(a[0]); }, PLAIN { return std::cosh(a[0]); }},
    {"tanh", 1, 1,
     REAL {
       constexpr int kNearlyOne = 200;  // 1 in all digits, and the powers get large
       if (Real(kNearlyOne) < absolute(a[0])) return a[0].negative() ? -1 : 1;
       return kept(hyperbolic_sine(a[0]) / hyperbolic_cosine(a[0]));
     },
     PLAIN { return std::tanh(a[0]); }},
    {"asinh", 1, 1, REAL { return area_sine(a[0]); }, PLAIN { return std::asinh(a[0]); }},
    {"acosh", 1, 1, REAL { return natural_logarithm(a[0] + square_root((a[0] - 1) * (a[0] + 1))); }, PLAIN { return std::acosh(a[0]); }},
    {"atanh", 1, 1, REAL { return area_tangent(a[0]); }, PLAIN { return std::atanh(a[0]); }},
    {"sqrt", 1, 1, REAL { return square_root(a[0]); }, PLAIN { return std::sqrt(a[0]); }},
    {"cbrt", 1, 1, REAL { return root(a[0], 3); }, PLAIN { return std::cbrt(a[0]); }},
    {"root", 2, 2, REAL { return root(a[0], a[1]); },
     PLAIN {
       const bool odd = std::fmod(std::abs(a[1]), 2.0) == 1.0;
       return a[0] < 0 && odd ? -std::pow(-a[0], 1 / a[1]) : std::pow(a[0], 1 / a[1]);
     }},
    {"exp", 1, 1, REAL { return exponential(a[0]); }, PLAIN { return std::exp(a[0]); }},
    {"ln", 1, 1, REAL { return natural_logarithm(a[0]); }, PLAIN { return std::log(a[0]); }},
    {"log", 1, 2, REAL { return a.size() == 1 ? decimal_logarithm(a[0]) : kept(decimal_logarithm(a[0]) / decimal_logarithm(a[1])); },
     PLAIN { return a.size() == 1 ? std::log10(a[0]) : std::log(a[0]) / std::log(a[1]); }},
    {"log2", 1, 1, REAL { return kept(decimal_logarithm(a[0]) / decimal_logarithm(2)); }, PLAIN { return std::log2(a[0]); }},
    {"abs", 1, 1, REAL { return absolute(a[0]); }, PLAIN { return std::abs(a[0]); }},
    {"sign", 1, 1, REAL { return a[0].zero() ? 0 : a[0].negative() ? -1 : 1; },
     PLAIN { return a[0] == 0 ? 0 : std::copysign(1.0, a[0]); }},
    {"floor", 1, 1, REAL { return floor(a[0]); }, PLAIN { return std::floor(a[0]); }},
    {"ceil", 1, 1, REAL { return -floor(-a[0]); }, PLAIN { return std::ceil(a[0]); }},
    {"trunc", 1, 1, REAL { return a[0].negative() ? -floor(-a[0]) : floor(a[0]); }, PLAIN { return std::trunc(a[0]); }},
    {"frac", 1, 1, REAL { return a[0].negative() ? a[0] + floor(-a[0]) : a[0] - floor(a[0]); }, PLAIN { return a[0] - std::trunc(a[0]); }},
    {"round", 1, 2, REAL { return rounded(a[0], a.size() == 1 ? 0 : static_cast<int>(whole_number(a[1], -Real::kWorking, Real::kWorking))); },
     PLAIN {
       constexpr double kTen = 10;
       const double by = a.size() == 1 ? 1 : std::pow(kTen, std::round(a[1]));
       return std::round(a[0] * by) / by;
     }},
    {"fact", 1, 1, REAL { return factorial(a[0]); }, PLAIN { return factorial(a[0]); }},
    {"ncr", 2, 2, REAL { return choose(a[0], a[1]); },
     PLAIN { return a[1] < 0 || a[1] > a[0] ? 0 : std::round(factorial(a[0]) / factorial(a[1]) / factorial(a[0] - a[1])); }},
    {"npr", 2, 2,
     REAL {
       constexpr std::int64_t kMost = 1'000'000'000'000;
       whole_number(a[0], 0, kMost);
       return falling(a[0], whole_number(a[1], 0, kMostFactors));
     },
     PLAIN { return a[1] < 0 || a[1] > a[0] ? 0 : std::round(factorial(a[0]) / factorial(a[0] - a[1])); }},
    {"gcd", 2, 2, REAL { return common_divisor(a[0], a[1]); }, PLAIN { return divisor(a[0], a[1]); }},
    {"lcm", 2, 2,
     REAL {
       const Real most = common_divisor(a[0], a[1]);
       return most.zero() ? Real(0) : absolute(a[0] / most * a[1]);
     },
     PLAIN { return std::abs(a[0] / divisor(a[0], a[1]) * a[1]); }},
    {"mod", 2, 2, REAL { return remainder(a[0], a[1]); }, PLAIN { return a[0] - a[1] * std::floor(a[0] / a[1]); }},
    {"min", 1, Function::kAny, REAL { return *std::ranges::min_element(a); }, PLAIN { return *std::ranges::min_element(a); }},
    {"max", 1, Function::kAny, REAL { return *std::ranges::max_element(a); }, PLAIN { return *std::ranges::max_element(a); }},
    {"sum", 1, Function::kAny, REAL { return sum_of(a); },
     PLAIN {
       double sum = 0;
       for (const double x : a) sum += x;
       return sum;
     }},
    {"avg", 1, Function::kAny, REAL { return sum_of(a) / Real(std::ssize(a)); },
     PLAIN {
       double sum = 0;
       for (const double x : a) sum += x;
       return sum / static_cast<double>(a.size());
     }},
    {"rand", 0, 0, REAL { return random_number(); }, PLAIN { return random_number().plain(); }},
};

#undef REAL
#undef PLAIN

struct Alias {
  std::string_view name, means;
};
constexpr Alias kAliases[] = {{"tg", "tan"},       {"ctg", "cot"},     {"cotg", "cot"},   {"cosec", "csc"},   {"arcsin", "asin"},
                              {"arccos", "acos"},  {"arctan", "atan"}, {"arctg", "atan"}, {"arcctg", "acot"}, {"arccot", "acot"},
                              {"sh", "sinh"},      {"ch", "cosh"},     {"th", "tanh"},    {"arsinh", "asinh"}, {"arcosh", "acosh"},
                              {"artanh", "atanh"}, {"lg", "log"},      {"lb", "log2"},    {"sgn", "sign"},    {"mean", "avg"},
                              {"int", "trunc"}};

}  // namespace

const Function *find_function(std::string_view name) {
  if (const auto alias = std::ranges::find(kAliases, name, &Alias::name); alias != std::end(kAliases)) name = alias->means;
  const auto it = std::ranges::find(kFunctions, name, &Function::name);
  return it == std::end(kFunctions) ? nullptr : it;
}

std::span<const Function> all_functions() { return kFunctions; }

Real factorial(const Real &a) {
  const std::int64_t n = whole_number(a, 0, kMostFactors);
  return falling(a, n);
}

double factorial(double a) { return a < 0 && a == std::floor(a) ? std::nan("") : std::tgamma(a + 1); }

}  // namespace nexo
