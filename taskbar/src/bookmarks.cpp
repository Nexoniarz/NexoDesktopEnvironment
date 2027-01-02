// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bookmarks.hpp"

#include <algorithm>
#include <string_view>
#include <system_error>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kStart = "nexo-bookmark-", kEnd = ".desktop", kFile = "file://";
constexpr int kMost = 1000;

bool is_control(char ch) { return static_cast<unsigned char>(ch) < ' ' || ch == '\x7f'; }

}  // namespace

std::string bookmark_address(const std::string &typed) {
  const auto first = typed.find_first_not_of(' '), last = typed.find_last_not_of(' ');
  if (first == std::string::npos) return {};
  std::string out = typed.substr(first, last - first + 1);
  // None of these is in an address, and they would end the quotes of the command.
  if (std::ranges::any_of(out, [](char ch) { return is_control(ch) || std::string_view(" \"\\`$<>").find(ch) != std::string_view::npos; })) return {};
  const auto colon = out.find(':');
  const bool port = colon != std::string::npos && colon + 1 < out.size() && out[colon + 1] >= '0' && out[colon + 1] <= '9';  // "localhost:631"
  if (colon == std::string::npos || port) out.insert(0, "https://");
  // A scheme such as "mailto", and not an option for the program that opens it.
  const std::string_view scheme = std::string_view(out).substr(0, out.find(':'));
  const auto is_letter = [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); };
  if (scheme.empty() || !is_letter(scheme[0])) return {};
  if (!std::ranges::all_of(scheme, [&](char ch) { return is_letter(ch) || (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.'; })) return {};
  return out.size() > scheme.size() + 1 ? out : std::string();
}

std::string bookmark_entry(const std::string &name, const std::string &address) {
  std::string shown = name, command;
  std::ranges::replace_if(shown, [](char ch) { return is_control(ch) || ch == '\\'; }, ' ');
  for (const char ch : address) command += ch == '%' ? std::string("%%") : std::string(1, ch);
  return "[Desktop Entry]\nType=Application\nName=" + shown + "\nExec=xdg-open \"" + command +
         "\"\nIcon=" + (address.starts_with(kFile) ? "folder" : "web-browser") + "\nNoDisplay=true\n";
}

std::optional<std::string> add_bookmark(const fs::path &folder, const std::string &name, const std::string &address) {
  std::error_code error;
  fs::create_directories(folder, error);
  for (int i = 1; i <= kMost; ++i) {
    const std::string id = std::string(kStart) + std::to_string(i) + std::string(kEnd);
    if (fs::exists(folder / id, error) || error) continue;
    if (!write_file(folder / id, bookmark_entry(name, address))) return std::nullopt;
    return id;
  }
  return std::nullopt;
}

bool is_bookmark(const std::string &id) { return id.starts_with(kStart) && id.ends_with(kEnd) && id.find('/') == std::string::npos; }

void remove_bookmark(const fs::path &folder, const std::string &id) {
  std::error_code error;
  if (is_bookmark(id)) fs::remove(folder / id, error);  // one that stays is only a file that nobody sees
}

}  // namespace nde
