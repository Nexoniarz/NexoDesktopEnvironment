// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "words.hpp"

#include <array>
#include <cstddef>
#include <utility>

namespace nde {

namespace {

bool is_octal(char ch) { return ch >= '0' && ch <= '7'; }

char control(char letter) {
  switch (letter) {
    case 'b': return '\b';
    case 'f': return '\f';
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'v': return '\v';
    default: return letter;
  }
}

}  // namespace

std::string unescape(std::string_view text) {
  constexpr std::size_t kMostDigits = 3;
  constexpr unsigned kByte = 0xFF, kOctal = 8;
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\\' || i + 1 == text.size()) {
      out += text[i];
      continue;
    }
    ++i;
    if (!is_octal(text[i])) {
      out += control(text[i]);
      continue;
    }
    unsigned value = 0;
    std::size_t digits = 0;
    for (; digits < kMostDigits && i + digits < text.size() && is_octal(text[i + digits]); ++digits)
      value = value * kOctal + static_cast<unsigned>(text[i + digits] - '0');
    i += digits - 1;
    out += static_cast<char>(value & kByte);
  }
  return out;
}

Word read_word(std::string_view line) {
  static constexpr std::array<std::pair<std::string_view, Word::Kind>, 5> kWords{
      {{"PAM_PROMPT_ECHO_OFF ", Word::Kind::AskSecret}, {"PAM_PROMPT_ECHO_ON ", Word::Kind::Ask},
       {"PAM_TEXT_INFO ", Word::Kind::Info}, {"PAM_ERROR_MSG ", Word::Kind::Error}, {"SUCCESS", Word::Kind::Success}}};
  for (const auto &[word, kind] : kWords)
    if (line.starts_with(word)) return {kind, unescape(line.substr(word.size()))};
  return {};
}

}  // namespace nde
