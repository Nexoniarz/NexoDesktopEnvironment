// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "text.hpp"

#include <NTK/n_draw.H>
#include <NTK/n_utf8.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

namespace nde {

std::string shortened(const std::string &text, int width) {
  constexpr const char *kMore = "…";
  if (n_width(text.c_str()) <= width) return text;
  std::string part = text;
  while (!part.empty() && n_width((part + kMore).c_str()) > width) {
    while (!part.empty() && (static_cast<unsigned char>(part.back()) & 0xC0) == 0x80)
      part.pop_back();  // the rest of a letter in UTF-8
    if (!part.empty()) part.pop_back();
  }
  return part + kMore;
}

std::string shortened_in_front(const std::string &text, int width) {
  constexpr const char *kMore = "…";
  if (n_width(text.c_str()) <= width) return text;
  std::size_t from = 0;
  do {
    ++from;
    while (from < text.size() && (static_cast<unsigned char>(text[from]) & 0xC0) == 0x80) ++from;  // within a letter
  } while (from < text.size() && n_width((kMore + text.substr(from)).c_str()) > width);
  return kMore + text.substr(std::min(from, text.size()));
}

std::string printable(const std::string &text) {
  std::string out;
  const char *end = text.data() + text.size();
  for (const char *at = text.data(); at < end;) {
    int length = 1;
    const unsigned letter = n_utf8decode(at, end, &length);
    const bool wrong = length == 1 && (static_cast<unsigned char>(*at) & 0x80) != 0;
    constexpr unsigned kDelete = 0x7F, kLastControl = 0x9F;
    if (wrong || letter < ' ' || (letter >= kDelete && letter <= kLastControl)) out += "\uFFFD";
    else out.append(at, static_cast<std::size_t>(length));
    at += length;
  }
  return out;
}

std::string format(const char *text, int number) {
  std::array<char, 200> out{};
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"  // msgfmt --check compares translations
  const int length = std::snprintf(out.data(), out.size(), text, number);
#pragma GCC diagnostic pop
  return length < 0 ? std::string() : std::string(out.data());
}

std::string format(const char *text, const std::string &word) {
  // By hand: a translation with another placeholder must not read what isn't there.
  std::string out = text;
  if (const std::size_t at = out.find("%s"); at != std::string::npos) out.replace(at, 2, word);
  return out;
}

std::string plain(const std::string &text) {
  static const std::vector<std::pair<std::string_view, char>> kLetters{
      {"ą", 'a'}, {"ć", 'c'}, {"ę", 'e'}, {"ł", 'l'}, {"ń", 'n'}, {"ó", 'o'}, {"ś", 's'},
      {"ź", 'z'}, {"ż", 'z'}, {"Ą", 'a'}, {"Ć", 'c'}, {"Ę", 'e'}, {"Ł", 'l'}, {"Ń", 'n'},
      {"Ó", 'o'}, {"Ś", 's'}, {"Ź", 'z'}, {"Ż", 'z'}, {"ä", 'a'}, {"ö", 'o'}, {"ü", 'u'},
      {"é", 'e'}, {"è", 'e'}, {"á", 'a'}, {"í", 'i'}, {"č", 'c'}, {"š", 's'}, {"ž", 'z'}};
  std::string out;
  for (std::size_t i = 0; i < text.size();) {
    const std::string_view rest = std::string_view(text).substr(i);
    const auto it = std::ranges::find_if(kLetters,
                                         [&](const auto &l) { return rest.starts_with(l.first); });
    if (it != kLetters.end()) {
      out += it->second;
      i += it->first.size();
    } else {
      const char ch = text[i++];
      out += ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
    }
  }
  return out;
}

std::string for_menu(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '/' || c == '\\' || c == '_') out += '\\';
    if (c == '&') out += '&';
    out += c;
  }
  return out;
}

}  // namespace nde
