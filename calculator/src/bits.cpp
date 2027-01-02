// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bits.hpp"

#include <algorithm>
#include <charconv>
#include <array>
#include <cstdint>

namespace nexo {

namespace {

constexpr std::size_t kLongest = 2000;
constexpr int kDeepest = 200;

int digit_of(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  constexpr int kTen = 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + kTen;
  if (c >= 'A' && c <= 'F') return c - 'A' + kTen;
  return -1;
}
bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

class Reader {
 public:
  Reader(std::string_view text, int base, Word word, std::uint64_t ans) : text_(text), base_(base), word_(word), ans_(ans) {}

  std::uint64_t all() {
    if (text_.size() > kLongest) throw CalcError{Problem::TooDeep, {}};
    const std::uint64_t out = level(0);
    skip();
    if (at_ < text_.size()) syntax();
    return out & word_.mask();
  }

 private:
  // The weakest first, as in C.
  static constexpr int kLevels = 6;

  [[noreturn]] void syntax() const { throw CalcError{Problem::Syntax, {}, at_}; }

  void skip() {
    for (;;) {
      if (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '_')) ++at_;
      else if (text_.substr(at_).starts_with("\u00A0") || text_.substr(at_).starts_with("\u202F")) at_ += text_.substr(at_).starts_with("\u00A0") ? 2 : 3;
      else return;
    }
  }

  bool take(std::string_view sign) {
    skip();
    if (!text_.substr(at_).starts_with(sign)) return false;
    at_ += sign.size();
    return true;
  }

  // A whole word only: "and" isn't in "ands", and "ad" is a number.
  bool take_word(std::string_view word) {
    skip();
    const std::string_view rest = text_.substr(at_);
    if (rest.size() < word.size()) return false;
    for (std::size_t i = 0; i < word.size(); ++i)
      if ((rest[i] | 0x20) != word[i]) return false;  // small letters
    if (rest.size() > word.size() && (is_letter(rest[word.size()]) || digit_of(rest[word.size()]) >= 0)) return false;
    at_ += word.size();
    return true;
  }

  std::uint64_t level(int which) {
    if (which == kLevels) return single();
    std::uint64_t left = level(which + 1);
    for (;;) {
      const auto right = [&] { return level(which + 1); };
      if (which == 0 && (take("|") || take_word("or"))) left |= right();
      else if (which == 1 && (take("^") || take_word("xor"))) left ^= right();
      else if (which == 2 && (take("&") || take_word("and"))) left &= right();
      else if (which == 3 && (take("<<") || take_word("lsh"))) left = shifted(left, right(), true);
      else if (which == 3 && (take(">>") || take_word("rsh"))) left = shifted(left, right(), false);
      else if (which == 4 && take("+")) left += right();
      else if (which == 4 && (take("-") || take("−"))) left -= right();
      else if (which == 5 && (take("*") || take("×"))) left *= right();
      else if (which == 5 && (take("/") || take("÷"))) left = divided(left, right(), false);
      else if (which == 5 && (take("%") || take_word("mod"))) left = divided(left, right(), true);
      else return left;
      left &= word_.mask();
    }
  }

  std::uint64_t shifted(std::uint64_t value, std::uint64_t by, bool to_left) const {
    const bool negative = word_.with_sign(value) < 0;
    if (by >= static_cast<std::uint64_t>(word_.bits)) return to_left || !negative ? 0 : word_.mask();
    if (to_left) return value << by;
    const std::uint64_t out = value >> by;
    return negative ? out | ~(word_.mask() >> by) : out;  // the sign stays
  }

  std::uint64_t divided(std::uint64_t a, std::uint64_t b, bool rest) const {
    if (b == 0) throw CalcError{Problem::DivisionByZero, {}};
    // Without signs, as the least number divided by -1 has no place.
    const bool minus_a = word_.with_sign(a) < 0, minus_b = word_.with_sign(b) < 0;
    const std::uint64_t left = minus_a ? (0 - a) & word_.mask() : a, right = minus_b ? (0 - b) & word_.mask() : b;
    const std::uint64_t out = rest ? left % right : left / right;
    return (rest ? minus_a : minus_a != minus_b) ? 0 - out : out;
  }

  std::uint64_t single() {
    if (++depth_ > kDeepest) throw CalcError{Problem::TooDeep, {}};
    std::uint64_t out = 0;
    if (take("-") || take("−")) out = 0 - single();
    else if (take("+")) out = single();
    else if (take("~") || take("!") || take_word("not")) out = ~single();
    else if (take_word("ans")) out = ans_;
    else if (take("(")) {
      out = level(0);
      if (!take(")") && at_ < text_.size()) syntax();
    } else {
      out = number();
    }
    --depth_;
    return out & word_.mask();
  }

  std::uint64_t number() {
    skip();
    int base = base_;
    if (at_ + 1 < text_.size() && text_[at_] == '0') {
      constexpr int kHex = 16, kOctal = 8, kBinary = 2, kDecimal = 10;
      const char c = static_cast<char>(text_[at_ + 1] | 0x20);
      const int other = c == 'x' ? kHex : c == 'o' ? kOctal : c == 'b' && base_ != kHex ? kBinary : c == 'd' && base_ != kHex ? kDecimal : 0;
      if (other > 0) {
        base = other;
        at_ += 2;
      }
    }
    std::uint64_t out = 0;
    bool any = false;
    for (;;) {
      const std::size_t before = at_;
      if (any) skip();  // between groups of digits
      const int digit = at_ < text_.size() ? digit_of(text_[at_]) : -1;
      if (digit < 0 || digit >= base || (at_ != before && begins_word())) {
        at_ = before;
        break;
      }
      if (out > (word_.mask() - static_cast<std::uint64_t>(digit)) / static_cast<std::uint64_t>(base)) throw CalcError{Problem::TooLarge, {}};
      out = out * static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(digit);
      any = true;
      ++at_;
    }
    if (!any || (at_ < text_.size() && (is_letter(text_[at_]) || digit_of(text_[at_]) >= 0))) syntax();
    return out;
  }

  // "and" and "ans" begin with a digit of base 16.
  bool begins_word() {
    const std::size_t at = at_;
    const bool out = take_word("and") || take_word("ans");
    at_ = at;
    return out;
  }

  std::string_view text_;
  int base_;
  Word word_;
  std::uint64_t ans_;
  std::size_t at_ = 0;
  int depth_ = 0;
};

}  // namespace

std::int64_t Word::with_sign(std::uint64_t value) const {
  value &= mask();
  if (value >> (bits - 1) == 0) return static_cast<std::int64_t>(value);
  return static_cast<std::int64_t>(value | ~mask());  // two's complement since C++20
}

std::uint64_t calculate_bits(std::string_view text, int base, Word word, std::uint64_t ans) { return Reader(text, base, word, ans).all(); }

std::string bits_text(std::uint64_t value, int base, Word word, std::string_view between) {
  constexpr int kDecimal = 10;
  constexpr std::size_t kMost = 70;  // 64 digits in base 2
  value &= word.mask();
  std::array<char, kMost> digits{};
  const std::to_chars_result end = base == kDecimal ? std::to_chars(digits.data(), digits.data() + digits.size(), word.with_sign(value))
                                                    : std::to_chars(digits.data(), digits.data() + digits.size(), value, base);
  const std::string_view raw(digits.data(), static_cast<std::size_t>(end.ptr - digits.data()));
  const std::size_t group = base == kDecimal || base == 8 ? 3 : 4, first = raw.starts_with('-') ? 1 : 0;
  std::string out;
  for (std::size_t i = 0; i < raw.size(); ++i) {
    if (i > first && (raw.size() - i) % group == 0) out += between;
    out += raw[i] >= 'a' ? static_cast<char>(raw[i] - 'a' + 'A') : raw[i];
  }
  return out;
}

}  // namespace nexo
