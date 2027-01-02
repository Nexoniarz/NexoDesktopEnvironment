// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "addresses.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <map>
#include <utility>

#include "file_work.hpp"

namespace nexo {

namespace {

constexpr std::array<std::string_view, 7> kKinds{"smb", "sftp", "ftp", "ftps", "dav", "davs", "nfs"};

std::string lower(std::string text) {
  for (char &ch : text)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return text;
}

struct Parts {
  std::string kind, user, server, folder;  // as escaped as they were; the folder begins with "/"
};

Parts split(const std::string &address) {
  Parts out;
  const auto colon = address.find("://");
  if (colon == std::string::npos) return out;
  out.kind = lower(address.substr(0, colon));
  const std::string rest = address.substr(colon + 3);
  const auto slash = std::min(rest.find('/'), rest.size());
  out.server = rest.substr(0, slash);
  out.folder = rest.substr(slash);
  if (const auto at = out.server.rfind('@'); at != std::string::npos) {
    out.user = out.server.substr(0, std::min(at, out.server.find(':')));
    out.server.erase(0, at + 1);
  }
  out.server = lower(out.server);
  return out;
}

bool good_server(const std::string &server) {
  constexpr std::size_t kLongest = 260;  // a name of DNS, and a port
  return !server.empty() && server.size() < kLongest && server.front() != '-' && server.front() != ':' &&
         std::ranges::all_of(server, [](unsigned char ch) {
           return ch >= 0x80 || (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  std::string_view(".-_:[]%").find(static_cast<char>(ch)) != std::string_view::npos;
         });
}

std::string first_folder(const std::string &folder) {
  const auto start = folder.find_first_not_of('/');
  return start == std::string::npos ? "" : folder.substr(start, folder.find('/', start) - start);
}

std::string without_port(const std::string &server) {
  if (server.ends_with(']')) return server;  // an address of IPv6
  return server.substr(0, server.rfind(':'));
}

// "server=nas,share=music", with the values escaped.
std::map<std::string, std::string> values_of(const std::string &folder) {
  std::map<std::string, std::string> out;
  for (std::size_t at = folder.find(':'); at != std::string::npos;) {
    const auto next = folder.find(',', at + 1);
    const std::string pair = folder.substr(at + 1, next == std::string::npos ? next : next - at - 1);
    if (const auto equals = pair.find('='); equals != std::string::npos)
      out[pair.substr(0, equals)] = nde::unescape_path(pair.substr(equals + 1));
    at = next;
  }
  return out;
}

std::string on_server(const std::string &folder, const std::string &server) {
  return folder.empty() ? server : folder + " (" + server + ")";
}

}  // namespace

std::string clean_address(const std::string &typed) {
  if (std::ranges::any_of(typed, [](unsigned char ch) { return ch < ' ' || ch == 0x7f; })) return {};
  const Parts p = split(typed);
  if (std::ranges::find(kKinds, p.kind) == kKinds.end() || !good_server(p.server)) return {};
  return p.kind + "://" + (p.user.empty() ? "" : p.user + "@") + p.server + (p.folder.empty() ? "/" : p.folder);
}

std::string make_address(std::string_view kind, const std::string &server, const std::string &folder,
                         const std::string &user) {
  if (!good_server(server)) return {};
  const auto start = folder.find_first_not_of('/');
  return clean_address(std::string(kind) + "://" + (user.empty() ? "" : nde::escape_path(user) + "@") + server + "/" +
                       (start == std::string::npos ? "" : nde::escape_path(folder.substr(start))));
}

bool is_server(const std::string &address) {
  const Parts p = split(address);
  return p.kind == "network" || (p.kind == "smb" && first_folder(p.folder).empty());
}

std::string name_of_address(const std::string &address) {
  const Parts p = split(address);
  const auto end = p.folder.find_last_not_of('/');
  if (end == std::string::npos) return p.server;
  const auto start = p.folder.rfind('/', end);
  return on_server(nde::unescape_path(p.folder.substr(start + 1, end - start)), p.server);
}

bool is_mount_of(const std::string &folder, const std::string &address) {
  const Parts p = split(address);
  auto values = values_of(folder);
  const std::string kind = folder.substr(0, folder.find(':'));
  if (p.kind == "smb")
    return kind == "smb-share" && lower(values["server"]) == without_port(p.server) &&
           lower(values["share"]) == lower(nde::unescape_path(first_folder(p.folder)));
  if (kind != p.kind && !(kind == "dav" && p.kind == "davs")) return false;
  return lower(values["host"]) == without_port(p.server) &&
         (p.user.empty() || values["user"] == nde::unescape_path(p.user));
}

std::string name_of_mount(const std::string &folder) {
  auto values = values_of(folder);
  const std::string server = values.contains("server") ? values["server"] : values["host"];
  return server.empty() ? folder : on_server(values["share"], server);
}

std::vector<NetworkDrive> read_network_drives(const std::filesystem::path &file) {
  std::vector<NetworkDrive> out;
  std::ifstream in(file);
  constexpr std::size_t kMost = 100;
  for (std::string line; std::getline(in, line) && out.size() < kMost;) {
    const auto space = line.find(' ');
    const std::string address = clean_address(line.substr(0, space));
    if (address.empty()) continue;
    std::string name = space == std::string::npos ? "" : line.substr(space + 1);
    out.push_back({address, name.empty() ? name_of_address(address) : name});
  }
  return out;
}

std::string network_drives_text(const std::vector<NetworkDrive> &drives) {
  std::string out = "# Drives in the network, written by nexo-files: the address and the name.\n";
  for (const NetworkDrive &drive : drives) {
    std::string name = drive.name;
    std::ranges::replace_if(name, [](unsigned char ch) { return ch < ' '; }, ' ');
    out += drive.address + " " + name + "\n";
  }
  return out;
}

std::vector<NetworkDrive> read_listing(const std::string &text) {
  constexpr std::string_view kName = "standard::display-name=", kTarget = "standard::target-uri=";
  std::vector<NetworkDrive> out;
  for (std::size_t at = 0; at < text.size();) {
    const auto end = std::min(text.find('\n', at), text.size());
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    const auto value = [&line](std::string_view key) -> std::string {
      const auto start = line.find(key);
      if (start == std::string::npos) return {};
      const auto next = line.find(" standard::", start);
      return line.substr(start + key.size(), next == std::string::npos ? next : next - start - key.size());
    };
    // What it leads to; or it is one itself.
    std::string address = value(kTarget);
    if (address.empty()) address = line.substr(0, line.find('\t'));
    if (!address.starts_with("network://")) address = clean_address(address);
    if (address.empty()) continue;
    std::string name = value(kName);
    out.push_back({address, name.empty() ? name_of_address(address) : name});
  }
  return out;
}

std::filesystem::path mounts_folder() {
  const char *folder = std::getenv("XDG_RUNTIME_DIR");
  return folder && *folder == '/' ? std::filesystem::path(folder).lexically_normal() / "gvfs" : std::filesystem::path();
}

bool is_remote(const std::filesystem::path &path) {
  const std::filesystem::path root = mounts_folder();
  return !root.empty() && std::ranges::mismatch(root, path).in1 == root.end();
}

}  // namespace nexo
