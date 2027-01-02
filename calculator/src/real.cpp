// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "real.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>

namespace nexo {

namespace {

constexpr int kLargestExponent = 100'000;

mpd_context_t context_with(int digits) {
  mpd_context_t c;
  mpd_maxcontext(&c);
  mpd_qsetprec(&c, digits);
  mpd_qsetemax(&c, kLargestExponent);
  mpd_qsetemin(&c, -kLargestExponent);
  mpd_qsetround(&c, MPD_ROUND_HALF_EVEN);
  mpd_qsettraps(&c, 0);
  return c;
}

const mpd_context_t &working() {
  static const mpd_context_t c = context_with(Real::kWorking);
  return c;
}

[[noreturn]] void fail(Problem problem) { throw CalcError{problem, {}}; }

// What went wrong; what is left is only that it isn't exact.
void look_at(std::uint32_t status, const mpd_t *value) {
  if (status & MPD_Malloc_error) throw std::bad_alloc();
  if (status & (MPD_Division_by_zero | MPD_Division_undefined)) fail(Problem::DivisionByZero);
  if (status & (MPD_Overflow | MPD_Division_impossible)) fail(Problem::TooLarge);
  if (status & MPD_IEEE_Invalid_operation) fail(Problem::OutOfDomain);
  if (mpd_isspecial(value)) fail(Problem::TooLarge);
}

}  // namespace

Real::Pointer Real::make() {
  Pointer value(mpd_qnew());
  if (!value) throw std::bad_alloc();
  return value;
}

Real::Real(std::int64_t value) : value_(make()) {
  std::uint32_t status = 0;
  mpd_qset_i64(value_.get(), value, &working(), &status);
  look_at(status, value_.get());
}

Real::Real(std::string_view digits) : value_(make()) {
  std::uint32_t status = 0;
  mpd_qset_string(value_.get(), std::string(digits).c_str(), &working(), &status);
  if (status & MPD_Conversion_syntax) fail(Problem::Syntax);
  look_at(status, value_.get());
  exact_ = (status & MPD_Inexact) == 0;
}

Real::Real(const Real &other) : value_(mpd_qncopy(other.value_.get())), exact_(other.exact_) {
  if (!value_) throw std::bad_alloc();
}

Real &Real::operator=(const Real &other) {
  if (this != &other) *this = Real(other);
  return *this;
}

template <class Work, class... Numbers>
Real Real::calculate(Work work, const Numbers &...numbers) {
  Real result;
  std::uint32_t status = 0;
  work(result.value_.get(), numbers.value_.get()..., &working(), &status);
  look_at(status, result.value_.get());
  result.exact_ = (status & MPD_Inexact) == 0 && (numbers.exact_ && ...);
  return result;
}

const Real &Real::pi() {
  static const Real value("3.14159265358979323846264338327950288419716939937510582097494459230781640628620899862803482534211706798");
  return value;
}

const Real &Real::e() {
  static const Real value = [] {
    Real one = calculate(mpd_qexp, Real(1));
    one.exact_ = false;
    return one;
  }();
  return value;
}

int Real::magnitude() const { return zero() ? 0 : static_cast<int>(mpd_adjexp(value_.get())); }

std::optional<std::int64_t> Real::small_whole() const {
  if (!whole()) return std::nullopt;
  std::uint32_t status = 0;
  const std::int64_t value = mpd_qget_i64(value_.get(), &status);
  if (status & MPD_IEEE_Invalid_operation) return std::nullopt;
  return value;
}

double Real::plain() const {
  // Not strtod(), which wants the point of the locale: seventeen digits and the power of ten.
  constexpr int kDigits = 17;
  const mpd_context_t c = context_with(kDigits);
  Real shorter;
  std::uint32_t status = 0;
  mpd_qplus(shorter.value_.get(), value_.get(), &c, &status);
  const int exponent = static_cast<int>(shorter.value_->exp);
  shorter.value_->exp = 0;
  const std::int64_t digits = mpd_qget_i64(shorter.value_.get(), &status);
  // In two steps, or 10^-320 would be zero before it is multiplied. Whole powers up to 22 are exact.
  if (exponent < 0 && exponent >= -std::numeric_limits<double>::max_exponent10)
    return static_cast<double>(digits) / std::pow(10.0, -exponent);
  return static_cast<double>(digits) * std::pow(10.0, exponent);
}

std::string Real::text(char point, int digits) const {
  mpd_context_t c = context_with(digits);
  mpd_qsetround(&c, MPD_ROUND_HALF_UP);
  Real shorter;
  std::uint32_t status = 0;
  mpd_qreduce(shorter.value_.get(), value_.get(), &c, &status);
  look_at(status, shorter.value_.get());
  if (shorter.zero()) return "0";
  constexpr int kMostZeros = 9;  // after the point, before it is written with a power
  const int first = shorter.magnitude();
  const bool with_power = first >= digits || first < -kMostZeros;
  const std::int64_t exponent = shorter.value_->exp;
  const bool minus = shorter.negative();
  // The digits alone.
  shorter.value_->exp = 0;
  mpd_set_positive(shorter.value_.get());
  const std::unique_ptr<char, void (*)(void *)> raw(mpd_to_sci(shorter.value_.get(), 1), mpd_free);
  if (!raw) throw std::bad_alloc();
  std::string out = raw.get();
  if (with_power) {
    if (out.size() > 1) out.insert(1, 1, point);
    out += 'e' + std::to_string(first);
  } else if (exponent > 0) {
    out.append(static_cast<std::size_t>(exponent), '0');
  } else if (exponent < 0) {
    const auto after = static_cast<std::size_t>(-exponent);
    if (out.size() <= after) out.insert(0, after - out.size() + 1, '0');
    out.insert(out.size() - after, 1, point);
  }
  return minus ? '-' + out : out;
}

Real Real::operator-() const {
  Real out = *this;
  if (!zero()) mpd_set_sign(out.value_.get(), negative() ? MPD_POS : MPD_NEG);
  return out;
}

namespace {

// What is left when two numbers that aren't exact cancel out is what they got wrong: √2·√2 − 2 is 0.
template <class Result>
Result without_noise(Result sum, const Real &a, const Real &b) {
  constexpr int kNoise = Real::kKept - 3;
  if (sum.exact() || sum.zero() || a.zero() || b.zero()) return sum;
  return sum.magnitude() < std::max(a.magnitude(), b.magnitude()) - kNoise ? Result(0) : sum;
}

}  // namespace

Real operator+(const Real &a, const Real &b) { return without_noise(Real::calculate(mpd_qadd, a, b), a, b); }
Real operator-(const Real &a, const Real &b) { return without_noise(Real::calculate(mpd_qsub, a, b), a, b); }
Real operator*(const Real &a, const Real &b) { return Real::calculate(mpd_qmul, a, b); }
Real operator/(const Real &a, const Real &b) { return Real::calculate(mpd_qdiv, a, b); }

int compare(const Real &a, const Real &b) {
  std::uint32_t status = 0;
  return mpd_qcmp(a.value_.get(), b.value_.get(), &status);
}

Real remainder(const Real &a, const Real &b) {
  if (b.zero()) fail(Problem::DivisionByZero);
  const Real rest = Real::calculate(mpd_qrem, a, b);
  return !rest.zero() && rest.negative() != b.negative() ? rest + b : rest;
}

Real kept(const Real &a) {
  if (a.exact_) return a;
  static const mpd_context_t c = context_with(Real::kKept);
  Real out;
  std::uint32_t status = 0;
  mpd_qplus(out.value_.get(), a.value_.get(), &c, &status);
  look_at(status, out.value_.get());
  out.exact_ = false;
  return out;
}

Real power(const Real &a, const Real &b) {
  if (b.zero()) return 1;  // also of zero, as everywhere
  if (a.zero() && b.negative()) fail(Problem::DivisionByZero);
  return kept(Real::calculate(mpd_qpow, a, b));
}
Real square_root(const Real &a) { return kept(Real::calculate(mpd_qsqrt, a)); }
Real exponential(const Real &a) { return kept(Real::calculate(mpd_qexp, a)); }
Real natural_logarithm(const Real &a) {
  if (a.zero()) fail(Problem::OutOfDomain);
  return kept(Real::calculate(mpd_qln, a));
}
Real decimal_logarithm(const Real &a) {
  if (a.zero()) fail(Problem::OutOfDomain);
  return kept(Real::calculate(mpd_qlog10, a));
}
Real floor(const Real &a) { return Real::calculate(mpd_qfloor, a); }

Real rounded(const Real &a, int digits) {
  if (a.value_->exp >= -digits) return a;  // no more digits than that
  Real out;
  std::uint32_t status = 0;
  mpd_context_t c = working();
  mpd_qsetround(&c, MPD_ROUND_HALF_UP);
  mpd_qrescale(out.value_.get(), a.value_.get(), -digits, &c, &status);
  look_at(status, out.value_.get());
  out.exact_ = a.exact_;
  return out;
}

Real absolute(const Real &a) { return a.negative() ? -a : a; }

std::optional<Fraction> as_fraction(const Real &value) {
  constexpr std::int64_t kMostBelow = 10'000, kMostAbove = 1'000'000'000;
  if (value.whole() || value.magnitude() > 9) return std::nullopt;
  // Continued fraction: each step takes the whole part and turns the rest over.
  std::int64_t above = 1, below = 0, above_before = 0, below_before = 1;
  Real rest = absolute(value);
  for (;;) {
    const std::optional<std::int64_t> part = floor(rest).small_whole();
    if (!part || *part > kMostAbove) return std::nullopt;
    const std::int64_t next_above = *part * above + above_before, next_below = *part * below + below_before;
    if (next_below > kMostBelow || next_above > kMostAbove) return std::nullopt;
    above_before = above, below_before = below;
    above = next_above, below = next_below;
    const Real off = absolute(Real(above) / Real(below) - absolute(value));
    if (off.zero() || off.magnitude() < -Real::kShown - 5) return Fraction{value.negative() ? -above : above, below};
    rest = Real(1) / (rest - floor(rest));
  }
}

}  // namespace nexo
