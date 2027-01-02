// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "text.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace nde {

namespace {

constexpr std::size_t kMaxText = 4096;  // bytes; far more than a popup shows
constexpr std::string_view kEllipsis = "\u2026";

bool is_continuation(char ch) { return (static_cast<unsigned char>(ch) & 0xC0) == 0x80; }

char lower(char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; }

// The length of a tag of the notification specification at the start of
// `s`, or 0.
std::size_t tag_length(std::string_view s) {
  std::size_t at = 1;
  if (at < s.size() && s[at] == '/') ++at;
  std::string name;
  while (at < s.size() && ((lower(s[at]) >= 'a' && lower(s[at]) <= 'z'))) name += lower(s[at++]);
  constexpr std::array<std::string_view, 6> kTags{"b", "i", "u", "a", "img", "br"};
  if (std::ranges::find(kTags, name) == kTags.end()) return 0;
  if (at < s.size() && s[at] != '>' && s[at] != ' ' && s[at] != '/') return 0;
  const auto end = s.find('>', at);
  return end == std::string_view::npos ? 0 : end + 1;
}

std::optional<std::pair<char, std::size_t>> entity(std::string_view s) {
  constexpr std::array<std::pair<std::string_view, char>, 6> kEntities{
      {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''},
       {"&#39;", '\''}}};
  for (const auto &[name, ch] : kEntities)
    if (s.starts_with(name)) return std::pair{ch, name.size()};
  return std::nullopt;
}

int hex(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  const char l = lower(ch);
  return l >= 'a' && l <= 'f' ? l - 'a' + 10 : -1;
}

}  // namespace

std::string plain_text(std::string_view text) {
  if (text.size() > kMaxText) {
    std::size_t end = kMaxText;
    while (end > 0 && is_continuation(text[end])) --end;  // not inside a character
    text = text.substr(0, end);
  }
  std::string out;
  for (std::size_t i = 0; i < text.size();) {
    const std::string_view rest = text.substr(i);
    if (rest[0] == '<') {
      if (const std::size_t length = tag_length(rest); length > 0) {
        if (rest.starts_with("<br")) out += '\n';
        i += length;
        continue;
      }
    } else if (rest[0] == '&') {
      if (const auto found = entity(rest)) {
        out += found->first;
        i += found->second;
        continue;
      }
    }
    const auto ch = static_cast<unsigned char>(rest[0]);
    if (ch == '\t') out += ' ';
    else if (ch >= 0x20 && ch != 0x7F) out += rest[0];
    else if (ch == '\n') out += '\n';
    ++i;
  }
  const auto first = out.find_first_not_of(" \n");
  if (first == std::string::npos) return {};
  return out.substr(first, out.find_last_not_of(" \n") - first + 1);
}

std::string shorten(const std::string &text,
                    const std::function<bool(const std::string &)> &fits) {
  if (fits(text)) return text;
  // All places the text may end: after words, or after any character where
  // a single word is too long.
  std::vector<std::size_t> words, characters;
  for (std::size_t i = 1; i < text.size(); ++i) {
    if (is_continuation(text[i])) continue;
    characters.push_back(i);
    if ((text[i] == ' ' || text[i] == '\n') && text[i - 1] != ' ' && text[i - 1] != '\n')
      words.push_back(i);
  }
  const auto cut = [&](std::size_t at) { return text.substr(0, at).append(kEllipsis); };
  for (const auto &places : {words, characters}) {
    // The last place that fits; shorter text always fits if longer does.
    const auto end = std::partition_point(places.begin(), places.end(),
                                          [&](std::size_t at) { return fits(cut(at)); });
    if (end != places.begin()) return cut(*(end - 1));
  }
  return std::string(kEllipsis);
}

std::string local_path(std::string_view uri) {
  constexpr std::string_view kScheme = "file://";
  if (uri.starts_with('/')) return std::string(uri);
  if (!uri.starts_with(kScheme)) return {};
  uri.remove_prefix(kScheme.size());
  if (uri.starts_with("localhost/")) uri.remove_prefix(std::string_view("localhost").size());
  if (!uri.starts_with('/')) return {};
  std::string path;
  for (std::size_t i = 0; i < uri.size(); ++i) {
    if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0) {
      const int byte = hex(uri[i + 1]) * 16 + hex(uri[i + 2]);
      if (byte == 0) return {};
      path += static_cast<char>(byte);
      i += 2;
    } else {
      path += uri[i];
    }
  }
  return path;
}

}  // namespace nde
