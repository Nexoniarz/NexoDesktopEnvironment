// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "config.hpp"

#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <clocale>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <system_error>

#include "apps.hpp"
#include "entries.hpp"
#include "lines.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

std::vector<std::string> split(std::string_view text, char between) {
  std::vector<std::string> out;
  while (!text.empty()) {
    const auto end = std::min(text.find(between), text.size());
    if (end > 0) out.emplace_back(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
  }
  return out;
}

template <class Number>
bool read_number(const std::string &text, Number &into, Number most) {
  Number value{};
  const char *const end = text.data() + text.size();
  const auto [rest, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc() || rest != end || value > most) return false;
  into = value;
  return true;
}

}  // namespace

bool read_config(const fs::path &file, Config &c, std::vector<std::string> &warnings) {
  constexpr uid_t kMostUser = 0xFFFFFFFEU;  // the one after it means "nobody" to the system
  constexpr unsigned kMostTerminal = 63;    // as Linux has them
  const auto text = [](std::string &into) {
    return [&into](const std::string &value) {
      into = value;
      return true;
    };
  };
  const auto whole_path = [](std::string &into) {
    return [&into](const std::string &value) {
      if (!value.starts_with('/')) return false;
      into = value;
      return true;
    };
  };
  const auto folder = [](fs::path &into) {
    return [&into](const std::string &value) {
      if (!value.starts_with('/')) return false;
      into = value;
      return true;
    };
  };
  const std::map<std::string, std::function<bool(const std::string &)>, std::less<>> known{
      {"Server", whole_path(c.server)},
      {"ServerArguments", [&](const std::string &v) { c.server_arguments = split(v, ' '); return true; }},
      {"Terminal", [&](const std::string &v) {
         unsigned number = 0;
         if (!read_number(v, number, kMostTerminal)) return false;
         c.terminal = static_cast<int>(number);
         return true;
       }},
      {"Seat", text(c.seat)},
      {"Greeter", whole_path(c.greeter)},
      {"GreeterUser", [&](const std::string &v) { c.greeter_user = v; return good_user_name(v); }},
      {"SessionWrapper", [&](const std::string &v) { c.wrapper = v; return v.empty() || v.starts_with('/'); }},
      {"SessionFolders", [&](const std::string &v) {
         c.session_folders.clear();
         for (const std::string &one : split(v, ':')) c.session_folders.emplace_back(one);
         return true;
       }},
      {"Session", text(c.session)},
      {"AutoLogin", [&](const std::string &v) {
         if (!v.empty() && !good_user_name(v)) return false;
         c.auto_login = v;
         return true;
       }},
      {"LeastUserId", [&](const std::string &v) { return read_number(v, c.least_user, kMostUser); }},
      {"MostUserId", [&](const std::string &v) { return read_number(v, c.most_user, kMostUser); }},
      {"HiddenUsers", [&](const std::string &v) { c.hidden_users = split(v, ','); return true; }},
      {"Path", text(c.path)},
      {"RunFolder", folder(c.run_folder)},
      {"StateFolder", folder(c.state_folder)}};
  return nde::read_lines(file, [&](std::string_view name, const std::string &value) {
    const auto it = known.find(name);
    if (it == known.end()) warnings.push_back("unknown setting \"" + std::string(name) + "\"");
    else if (!it->second(value)) warnings.push_back("bad value \"" + value + "\" for \"" + std::string(name) + "\"");
  });
}

std::vector<SessionInfo> find_sessions(const std::vector<fs::path> &folders, const std::string &path) {
  nde::AppContext context;
  if (const char *locale = std::setlocale(LC_MESSAGES, nullptr)) context.locale = locale;
  for (const std::string &one : split(path, ':')) context.path.emplace_back(one);
  std::map<std::string, SessionInfo> found;
  for (const fs::path &folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error)) {
      const fs::path &file = it->path();
      std::error_code gone;
      constexpr std::uintmax_t kMostSize = 256 * 1024;  // it is a few lines
      if (file.extension() != ".desktop" || !fs::is_regular_file(file, gone) || fs::file_size(file, gone) > kMostSize || gone) continue;
      std::ifstream in(file, std::ios::binary);
      const std::string raw{std::istreambuf_iterator<char>(in), {}};
      // Of old they have a type of their own, or none; all else is as with programs.
      const std::string text = nde::with_key(raw, "Desktop Entry", "Type", "Application");
      const std::string id = file.stem().string();
      const auto app = nde::parse_app(text, id, file.string(), context);
      if (!app || app->command.empty() || !app->for_us || found.contains(id)) continue;
      found.emplace(id, SessionInfo{id, app->name, nde::read_key(file, "Desktop Entry", "DesktopNames").value_or(""), app->command});
      std::string &desktops = found.at(id).desktops;
      std::ranges::replace(desktops, ';', ':');
      while (desktops.ends_with(':')) desktops.pop_back();
    }
  }
  std::vector<SessionInfo> out;
  for (auto &[id, session] : found) out.push_back(std::move(session));
  std::ranges::sort(out, {}, &SessionInfo::name);
  return out;
}

std::string find_program(const std::string &name, const std::string &path) {
  if (name.find('/') != std::string::npos) return name.starts_with('/') ? name : std::string();
  for (const std::string &folder : split(path, ':'))
    if (const std::string file = folder + "/" + name; access(file.c_str(), X_OK) == 0) return file;
  return {};
}

bool good_user_name(std::string_view name) {
  constexpr std::size_t kLongest = 256;
  // Not for the system's own rules, which differ: only what could mean something else elsewhere.
  return !name.empty() && name.size() <= kLongest && name.front() != '-' && name != "." && name != ".." &&
         std::ranges::none_of(name, [](char c) {
           return static_cast<unsigned char>(c) <= ' ' || c == '/' || c == ':' || c == '=' || c == '\x7f';
         });
}

std::string Memory::user() const {
  std::string out;
  nde::read_lines(file_, [&](std::string_view name, const std::string &value) {
    if (name == "User" && good_user_name(value)) out = value;
  });
  return out;
}

std::string Memory::session_of(const std::string &user) const {
  std::string out;
  nde::read_lines(file_, [&](std::string_view name, const std::string &value) {
    if (name == "Session." + user) out = value;
  });
  return out;
}

bool Memory::remember(const std::string &user, const std::string &session) const {
  std::map<std::string, std::string> sessions;
  nde::read_lines(file_, [&](std::string_view name, const std::string &value) {
    if (name.starts_with("Session.")) sessions[std::string(name)] = value;
  });
  sessions["Session." + user] = session;
  std::string text = "User=" + user + "\n";
  for (const auto &[name, value] : sessions) text += name + "=" + value + "\n";
  return nde::write_file(file_, text);
}

}  // namespace nexo
