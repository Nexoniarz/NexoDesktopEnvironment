// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "keyboard_layouts.hpp"

#include <libintl.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "apps.hpp"

namespace nde {

namespace {
namespace fs = std::filesystem;
constexpr const char *kDomain = "xkeyboard-config";
}  // namespace

std::vector<KeyboardLayout> parse_layouts(std::string_view rules) {
  std::vector<KeyboardLayout> out;
  bool inside = false;
  while (!rules.empty()) {
    const std::size_t end = rules.find('\n');
    std::string_view line = rules.substr(0, end);
    rules.remove_prefix(end == std::string_view::npos ? rules.size() : end + 1);
    if (line.starts_with('!')) {
      inside = line.starts_with("! layout");
      continue;
    }
    const std::size_t first = line.find_first_not_of(' ');
    if (!inside || first == std::string_view::npos) continue;
    line.remove_prefix(first);
    const std::size_t gap = line.find(' ');
    const std::size_t name = gap == std::string_view::npos ? gap : line.find_first_not_of(' ', gap);
    const std::string_view id = line.substr(0, gap);
    if (name != std::string_view::npos && id != "custom") out.push_back({std::string(id), std::string(line.substr(name))});
  }
  return out;
}

std::vector<KeyboardLayout> keyboard_layouts() {
  std::vector<fs::path> roots;
  if (const char *root = std::getenv("XKB_CONFIG_ROOT")) roots.emplace_back(root);
  for (const fs::path &data : data_folders()) roots.push_back(data / "X11" / "xkb");
  roots.emplace_back(NDE_XKB_BASE);
  for (const fs::path &root : roots) {
    for (const char *file : {"evdev.lst", "base.lst"}) {
      std::ifstream in(root / "rules" / file, std::ios::binary);
      std::vector<KeyboardLayout> out = parse_layouts(std::string(std::istreambuf_iterator<char>(in), {}));
      if (out.empty()) continue;
      // Its translations are beside it: share/X11/xkb and share/locale.
      // By name, as xkb may be a link to a folder elsewhere.
      const fs::path here = root.lexically_normal().parent_path().parent_path() / "locale";
      bindtextdomain(kDomain, here.c_str());
      bind_textdomain_codeset(kDomain, "UTF-8");
      for (KeyboardLayout &layout : out) layout.name = dgettext(kDomain, layout.name.c_str());
      std::ranges::sort(out, {}, &KeyboardLayout::name);
      return out;
    }
  }
  return {};
}

}  // namespace nde
