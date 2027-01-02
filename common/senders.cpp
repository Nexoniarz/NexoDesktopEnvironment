// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "senders.hpp"

#include <algorithm>
#include <string_view>

#include "file_work.hpp"
#include "lines.hpp"

namespace nde {

namespace {

constexpr const char *kFile = "senders.conf";
constexpr std::size_t kMost = 100;       // whoever is on the bus can call itself anything
constexpr std::size_t kLongestKey = 200;  // bytes

}  // namespace

std::string sender_key(const std::string &desktop_entry, const std::string &app_name) {
  constexpr std::string_view kEnding = ".desktop";
  std::string key = desktop_entry.empty() ? app_name : desktop_entry.substr(desktop_entry.rfind('/') + 1);
  if (key.ends_with(kEnding)) key.resize(key.size() - kEnding.size());
  return key.size() <= kLongestKey ? key : std::string();
}

std::set<std::string> read_muted(const std::string &text) {
  std::set<std::string> out;
  for (std::string_view rest = text; !rest.empty();) {
    const std::string_view one = rest.substr(0, rest.find(';'));
    if (!one.empty()) out.insert(unescape_path(std::string(one)));
    rest.remove_prefix(std::min(one.size() + 1, rest.size()));
  }
  return out;
}

std::string muted_text(const std::set<std::string> &keys) {
  std::string out;
  for (const std::string &key : keys) {
    if (key.empty()) continue;
    if (!out.empty()) out += ';';
    out += escape_path(key);
  }
  return out;
}

std::vector<Sender> read_senders() {
  std::vector<Sender> out;
  read_lines(config_file(kFile), [&out](std::string_view name, const std::string &value) {
    const std::string key = unescape_path(std::string(name));
    if (!key.empty() && out.size() < kMost && std::ranges::find(out, key, &Sender::key) == out.end()) out.push_back({key, unescape_path(value)});
  });
  return out;
}

bool save_senders(const std::vector<Sender> &senders) {
  std::string text = "# Programs that have sent notifications, written by nexo-notify.\n";
  for (std::size_t i = senders.size() > kMost ? senders.size() - kMost : 0; i < senders.size(); ++i)
    text += escape_path(senders[i].key) + '=' + escape_path(senders[i].name) + '\n';
  return write_file(config_file(kFile), text);
}

}  // namespace nde
