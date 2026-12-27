// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "system_info.hpp"

#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>
#if __has_include(<sys/sysctl.h>) && !defined(__linux__)
#include <sys/types.h>
#include <sys/sysctl.h>
#define NDE_HAS_SYSCTL 1
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "i18n.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;

std::string trimmed(std::string text) {
  const auto space = [](unsigned char ch) { return std::isspace(ch) != 0 || ch == 0; };
  while (!text.empty() && space(static_cast<unsigned char>(text.back()))) text.pop_back();
  std::size_t first = 0;
  while (first < text.size() && space(static_cast<unsigned char>(text[first]))) ++first;
  return text.substr(first);
}

std::string read_file(const fs::path &file) {
  constexpr std::size_t kMost = 64 * 1024;
  std::ifstream in(file, std::ios::binary);
  std::string text(kMost, '\0');
  in.read(text.data(), static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  return text;
}

std::string first_line(const fs::path &file) {
  std::istringstream lines(read_file(file));
  std::string line;
  std::getline(lines, line);
  return trimmed(line);
}

// The value of the first line "name : value" in such a file of the kernel.
std::string field_of(const std::string &text, std::string_view name) {
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    const auto colon = line.find(':');
    if (colon != std::string::npos && trimmed(line.substr(0, colon)) == name) return trimmed(line.substr(colon + 1));
  }
  return {};
}

#ifdef NDE_HAS_SYSCTL
std::string sysctl_text(const char *name) {
#if defined(__OpenBSD__)
  static_cast<void>(name);  // it has numbers only
  return {};
#else
  std::array<char, 256> text{};
  std::size_t size = text.size() - 1;
  return sysctlbyname(name, text.data(), &size, nullptr, 0) == 0 ? trimmed(text.data()) : std::string();
#endif
}
#endif

std::string processor() {
  const std::string cpus = read_file("/proc/cpuinfo");
  for (const char *name : {"model name", "cpu model", "cpu", "uarch"})  // x86, MIPS, PowerPC, RISC-V
    if (std::string value = field_of(cpus, name); !value.empty()) return value;
#ifdef NDE_HAS_SYSCTL
  for (const char *name : {"hw.model", "machdep.cpu_brand"})
    if (std::string value = sysctl_text(name); !value.empty()) return value;
#endif
  return {};
}

std::string model() {
  const fs::path dmi = "/sys/class/dmi/id";
  // What the makers of boards leave when there is nothing to say.
  const auto real = [](const std::string &text) {
    for (const char *filler : {"To Be Filled By O.E.M.", "System Product Name", "System manufacturer",
                               "Default string", "Not Applicable", "None"})
      if (text == filler) return false;
    return !text.empty();
  };
  for (const auto &[maker_file, name_file] : {std::pair{"sys_vendor", "product_name"}, std::pair{"board_vendor", "board_name"}}) {
    std::string maker = first_line(dmi / maker_file);
    const std::string name = first_line(dmi / name_file);
    if (!real(name)) continue;
    for (const char *end : {" Co., Ltd.", " Inc.", ", Inc.", " Corporation", " COMPUTER INC.", " Technology"})
      if (maker.ends_with(end)) maker.resize(maker.size() - std::string_view(end).size());
    return real(maker) && !name.starts_with(maker) ? maker + " " + name : name;
  }
  if (std::string tree = first_line("/proc/device-tree/model"); !tree.empty()) return tree;
#ifdef NDE_HAS_SYSCTL
  for (const char *name : {"hw.fv.model", "machdep.dmi.system-product"})
    if (std::string value = sysctl_text(name); !value.empty()) return value;
#endif
  return {};
}

std::vector<GraphicsCard> graphics() {
  std::vector<GraphicsCard> out;
  std::error_code error;
  for (const auto &entry : fs::directory_iterator("/sys/class/drm", error)) {
    const std::string name = entry.path().filename().string();
    if (!name.starts_with("card") || name.find('-') != std::string::npos) continue;
    const fs::path device = entry.path() / "device";
    const std::string vendor = first_line(device / "vendor");
    GraphicsCard card;
    if (vendor == "0x1002") card.name = "AMD Radeon";
    else if (vendor == "0x8086") card.name = "Intel Graphics";
    else if (vendor == "0x10de") {
      const std::string bus = fs::canonical(device, error).filename().string();
      card.name = error ? std::string() : field_of(read_file("/proc/driver/nvidia/gpus/" + bus + "/information"), "Model");
      if (card.name.empty()) card.name = "NVIDIA";
    } else continue;
    const std::string memory = first_line(device / "mem_info_vram_total");  // of amdgpu
    std::from_chars(memory.data(), memory.data() + memory.size(), card.memory);
    out.push_back(std::move(card));
  }
  return out;
}

}  // namespace

std::string os_release_value(const std::string &text, std::string_view name) {
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    if (!line.starts_with(name) || line.size() <= name.size() || line[name.size()] != '=') continue;
    const std::string raw = trimmed(line.substr(name.size() + 1));
    const bool quoted = raw.size() >= 2 && (raw[0] == '"' || raw[0] == '\'') && raw.back() == raw[0];
    if (!quoted) return raw;
    std::string value;
    for (std::size_t i = 1; i + 1 < raw.size(); ++i) {
      if (raw[0] == '"' && raw[i] == '\\' && i + 2 < raw.size()) ++i;
      value += raw[i];
    }
    return value;
  }
  return {};
}

namespace {

void leave_out(std::string &name, std::initializer_list<std::string_view> noise) {
  for (const std::string_view word : noise)
    for (auto at = name.find(word); at != std::string::npos; at = name.find(word)) name.erase(at, word.size());
}

}  // namespace

std::string plain_graphics_name(std::string name) {
  leave_out(name, {"(R)", "(TM)", "(tm)", "(r)"});
  if (const auto at = name.find(" ("); at != std::string::npos) name.resize(at);  // the driver and the chip
  return trimmed(name);
}

std::string plain_processor_name(std::string name) {
  leave_out(name, {"(R)", "(TM)", "(tm)", "(r)", " CPU", " Processor"});
  if (const auto at = name.find(" with "); at != std::string::npos) name.resize(at);
  if (const auto at = name.find(" @ "); at != std::string::npos) name.resize(at);
  // " 16-Core": the threads are told about on their own.
  if (const auto at = name.find("-Core"); at != std::string::npos) {
    name.resize(at);
    name.resize(name.find_last_not_of("0123456789") + 1);  // npos + 1 is 0
  }
  std::string out;
  for (const char ch : name)
    if (ch != ' ' || (!out.empty() && out.back() != ' ')) out += ch;
  return trimmed(out);
}

std::string size_text(std::uint64_t bytes, bool thousands) {
  const double step = thousands ? 1000 : 1024;
  static constexpr std::array<const char *, 5> kBinary{"B", "KiB", "MiB", "GiB", "TiB"}, kDecimal{"B", "kB", "MB", "GB", "TB"};
  const auto &units = thousands ? kDecimal : kBinary;
  double value = static_cast<double>(bytes);
  std::size_t unit = 0;
  while (value >= step && unit + 1 < units.size()) {
    value /= step;
    ++unit;
  }
  std::array<char, 64> text{};
  std::snprintf(text.data(), text.size(), "%.*f %s", unit < 2 || value >= 100 ? 0 : 1, value, units[unit]);
  return text.data();
}

std::vector<GraphicsCard> parse_graphics_cards(const std::string &text) {
  constexpr std::size_t kMost = 16;
  std::vector<GraphicsCard> out;
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line) && out.size() < kMost;) {
    GraphicsCard card;
    const auto [end, error] = std::from_chars(line.data(), line.data() + line.size(), card.memory);
    if (error != std::errc() || end == line.data() + line.size() || *end != '\t') continue;
    card.name = line.substr(static_cast<std::size_t>(end - line.data()) + 1);
    if (!card.name.empty()) out.push_back(std::move(card));
  }
  return out;
}

SystemInfo read_system() {
  SystemInfo out;
  std::string release = read_file("/etc/os-release");
  if (release.empty()) release = read_file("/usr/lib/os-release");
  if (release.empty()) release = read_file("/var/run/os-release");  // FreeBSD
  out.name = os_release_value(release, "PRETTY_NAME");
  out.build = os_release_value(release, "BUILD_ID");
  out.home = os_release_value(release, "HOME_URL");
  out.logo = os_release_value(release, "LOGO");
  utsname names{};
  if (uname(&names) == 0) {
    out.kernel = std::string(names.sysname) + " " + names.release;
    out.machine = names.machine;
    out.host = names.nodename;
    if (out.name.empty()) out.name = out.kernel;
  }
  return out;
}

HardwareInfo read_hardware() {
  HardwareInfo out;
  out.model = model();
  out.processor = plain_processor_name(processor());
  out.threads = static_cast<int>(std::max(sysconf(_SC_NPROCESSORS_ONLN), 0L));
  const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGESIZE);
  if (pages > 0 && page > 0) out.memory = static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page);
  struct statvfs disk {};
  if (statvfs("/", &disk) == 0) {
    out.disk = static_cast<std::uint64_t>(disk.f_blocks) * disk.f_frsize;
    out.disk_free = static_cast<std::uint64_t>(disk.f_bavail) * disk.f_frsize;
  }
  out.graphics = graphics();
  return out;
}

}  // namespace nde
