// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "appimage.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kElf = "\x7f" "ELF";
constexpr std::size_t kMarkAt = 8;  // "AI" and the type, in bytes that ELF doesn't use
constexpr std::size_t kHeader = 64;  // of an ELF file with 64 bits; the other one is shorter
constexpr std::string_view kSquash = "hsqs";

std::string start_of(const fs::path &file, std::size_t length) {
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return {};  // a pipe would wait for somebody to write
  std::ifstream in(file, std::ios::binary);
  std::string out(length, '\0');
  in.read(out.data(), static_cast<std::streamsize>(length));
  out.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  return out;
}

bool has_ending(const fs::path &file) {
  std::string ending = file.extension().string();
  for (char &ch : ending)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return ending == ".appimage";
}

// A number of the header, in the byte order that the file says.
std::uint64_t number_at(std::string_view header, std::size_t at, std::size_t length, bool little) {
  std::uint64_t out = 0;
  for (std::size_t i = 0; i < length; ++i) {
    const auto byte = static_cast<unsigned char>(header[at + (little ? length - 1 - i : i)]);
    out = out << 8 | byte;
  }
  return out;
}

bool is_inside(const fs::path &file, const fs::path &folder) {
  return std::ranges::mismatch(folder, file).in1 == folder.end();
}

// Between two quotes of an entry. What would have to be escaped there, twice, isn't taken.
bool can_be_quoted(const std::string &path) {
  return std::ranges::none_of(path, [](char ch) {
    return static_cast<unsigned char>(ch) < ' ' || ch == '"' || ch == '\\' || ch == '`' || ch == '$' || ch == '\x7f';
  });
}

std::string one_line(std::string text) {
  std::ranges::replace_if(text, [](char ch) { return static_cast<unsigned char>(ch) < ' ' || ch == '\\'; }, ' ');
  return text;
}

std::string name_of_file(const fs::path &file) {
  std::string name = one_line(file.stem().string());
  // "Krita-5.2.2-x86_64" is "Krita" for people.
  for (const char mark : {'-', '_'})
    for (auto at = name.find(mark); at != std::string::npos; at = name.find(mark, at + 1)) {
      const std::string_view rest = std::string_view(name).substr(at + 1);
      const bool version = !rest.empty() && ((rest[0] >= '0' && rest[0] <= '9') || rest.starts_with("x86") || rest.starts_with("aarch64") || rest.starts_with("linux"));
      if (at == 0 || !version) continue;
      name.resize(at);
      break;
    }
  return name;
}

}  // namespace

bool is_appimage(const fs::path &file) {
  const std::string start = start_of(file, kMarkAt + 3);
  if (!start.starts_with(kElf)) return false;
  const bool marked = start.size() == kMarkAt + 3 && start[kMarkAt] == 'A' && start[kMarkAt + 1] == 'I' &&
                      (start[kMarkAt + 2] == 1 || start[kMarkAt + 2] == 2);
  return marked || has_ending(file);
}

bool may_run(const fs::path &file) { return access(file.c_str(), X_OK) == 0; }

bool allow_to_run(const fs::path &file) {
  struct stat info {};
  constexpr mode_t kAccess = 07777;
  return stat(file.c_str(), &info) == 0 && chmod(file.c_str(), (info.st_mode & kAccess) | S_IXUSR) == 0;
}

std::vector<std::string> appimage_command(const fs::path &file) {
  constexpr const char *kRunner = "appimage-run";
  if (has_program(kRunner)) return {kRunner, file.string()};
  return {file.string()};
}

std::optional<std::uint64_t> packed_folder(const fs::path &file) {
  const std::string head = start_of(file, kHeader);
  constexpr std::size_t kClassAt = 4, kOrderAt = 5;
  constexpr char kWide = 2, kLittle = 1;
  if (head.size() < kHeader || !head.starts_with(kElf)) return std::nullopt;
  const bool wide = head[kClassAt] == kWide, little = head[kOrderAt] == kLittle;
  // It comes after the last part of the program itself, which is its table of sections:
  // e_shoff, e_shentsize and e_shnum of the ELF header.
  const std::uint64_t table = wide ? number_at(head, 0x28, 8, little) : number_at(head, 0x20, 4, little);
  const std::uint64_t size = number_at(head, wide ? 0x3A : 0x2E, 2, little), count = number_at(head, wide ? 0x3C : 0x30, 2, little);
  std::error_code error;
  const std::uint64_t length = fs::file_size(file, error), tables = size * count;
  if (error || table >= length || tables >= length - table) return std::nullopt;
  const std::uint64_t at = table + tables;
  std::ifstream in(file, std::ios::binary);
  std::string magic(kSquash.size(), '\0');
  if (!in.seekg(static_cast<std::streamoff>(at)) || !in.read(magic.data(), static_cast<std::streamsize>(magic.size()))) return std::nullopt;
  return magic == kSquash ? std::optional(at) : std::nullopt;
}

fs::path entry_of_appimage(const fs::path &file) {
  std::string name = file.filename().string();
  std::ranges::replace_if(name, [](char ch) {
    return !((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-');
  }, '_');
  return data_folders().front() / "applications" / ("appimage-" + name + ".desktop");
}

std::optional<std::string> appimage_entry(const fs::path &file, const std::optional<App> &inside, const fs::path &icon) {
  const std::string path = file.string();
  if (!file.is_absolute() || !can_be_quoted(path) || !can_be_quoted(icon.string())) return std::nullopt;
  std::string escaped;
  for (const char ch : path) {
    escaped += ch;
    if (ch == '%') escaped += ch;  // which begins a code
  }
  std::string exec;
  for (const std::string &word : appimage_command(file)) exec += word == path ? "\"" + escaped + "\"" : word + " ";
  std::string out = "[Desktop Entry]\nType=Application\nName=" + (inside ? one_line(inside->name) : name_of_file(file)) + "\nExec=" + exec + " %U\nTryExec=" + path +
                    "\nIcon=" + (icon.empty() ? "application-x-executable" : icon.string()) + "\n";
  const auto add_list = [&out](const char *key, const std::vector<std::string> &values) {
    if (values.empty()) return;
    out += std::string(key) + "=";
    for (const std::string &value : values) out += one_line(value) + ";";
    out += "\n";
  };
  if (inside) {
    if (!inside->wm_class.empty()) out += "StartupWMClass=" + one_line(inside->wm_class) + "\n";
    if (inside->terminal) out += "Terminal=true\n";
    add_list("Categories", inside->categories);
    add_list("MimeType", inside->types);
  }
  return out;
}

Unpacked look_into(const fs::path &folder, const AppContext &context) {
  Unpacked out;
  std::error_code error;
  const fs::path root = fs::canonical(folder, error);
  if (error) return out;
  constexpr std::uintmax_t kMostEntry = 1024 * 1024, kMostIcon = 16 * 1024 * 1024;
  // A link may lead out of it, to any file of the user.
  const auto real = [&root](const fs::path &file, std::uintmax_t most) -> fs::path {
    std::error_code gone;
    const fs::path path = fs::canonical(file, gone);
    return !gone && is_inside(path, root) && fs::is_regular_file(path, gone) && fs::file_size(path, gone) <= most && !gone ? path : fs::path();
  };
  for (fs::directory_iterator it(root, error); !error && it != fs::directory_iterator() && !out.app; it.increment(error)) {
    if (it->path().extension() != ".desktop") continue;
    const fs::path file = real(it->path(), kMostEntry);
    if (file.empty()) continue;
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    out.app = parse_app(text, it->path().filename().string(), file.string(), context);
    if (out.app && out.app->name.empty()) out.app.reset();
  }
  std::vector<fs::path> pictures;
  if (out.app && !out.app->icon.empty() && out.app->icon.find('/') == std::string::npos)
    for (const char *ending : {".svg", ".png"}) pictures.push_back(root / (out.app->icon + ending));
  pictures.push_back(root / ".DirIcon");
  for (const fs::path &picture : pictures)
    if (fs::path file = real(picture, kMostIcon); !file.empty()) {
      out.icon = std::move(file);
      break;
    }
  return out;
}

}  // namespace nde
