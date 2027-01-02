// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "colour_schemes.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>

#include "colours.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kSuffix = ".theme.json";
constexpr std::uintmax_t kLargest = 64 * 1024;  // ours have two KiB

struct Part {
  const char *name;
  std::uint32_t ColourScheme::*colour;
};
constexpr std::array<Part, 6> kParts{{{"window", &ColourScheme::window}, {"panel", &ColourScheme::panel}, {"field", &ColourScheme::field},
                                      {"button", &ColourScheme::key}, {"ink", &ColourScheme::text}, {"main", &ColourScheme::accent}}};

// As WCAG has it: how light a colour is, from 0 to 1.
double luminance(std::uint32_t rgb) {
  const auto part = [rgb](int shift) {
    const double value = (rgb >> shift & 0xFFU) / 255.0;
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * part(16) + 0.7152 * part(8) + 0.0722 * part(0);
}
double contrast(std::uint32_t a, std::uint32_t b) {
  const double one = luminance(a), two = luminance(b);
  return (std::max(one, two) + 0.05) / (std::min(one, two) + 0.05);
}

// In a string of JSON: only what people write, without what would need an escape.
std::string plain_name(const std::string &name) {
  std::string out;
  for (const char ch : name) out += static_cast<unsigned char>(ch) < ' ' || ch == '"' || ch == '\\' || ch == '\x7f' ? ' ' : ch;
  return out;
}

// What is behind `"name": "` in the text.
std::optional<std::string> text_of(std::string_view text, std::string_view name) {
  const std::string start = "\"" + std::string(name) + "\": \"";
  const auto at = text.find(start);
  if (at == std::string_view::npos) return std::nullopt;
  const auto begin = at + start.size(), end = text.find('"', begin);
  if (end == std::string_view::npos) return std::nullopt;
  return std::string(text.substr(begin, end - begin));
}

// "252,252,252", or with an opacity behind it, or "#fcfcfc".
std::optional<std::uint32_t> kde_colour(std::string_view text) {
  if (text.starts_with('#')) {
    std::string small(text);
    std::ranges::transform(small, small.begin(), [](char c) { return c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c; });
    return read_rgb(small);
  }
  std::uint32_t rgb = 0;
  for (int i = 0; i < 3; ++i) {
    while (text.starts_with(' ')) text.remove_prefix(1);
    unsigned part = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), part);
    if (error != std::errc() || part > 0xFF) return std::nullopt;
    rgb = rgb << 8 | part;
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    if (text.starts_with(',')) text.remove_prefix(1);
    else if (i < 2) return std::nullopt;
  }
  return rgb;
}

std::optional<std::string> contents(const fs::path &file) {
  std::error_code error;
  const std::uintmax_t size = fs::file_size(file, error);
  if (error || size > kLargest) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

bool ColourScheme::is_dark() const { return luminance(window) < luminance(text); }

bool ColourScheme::readable() const {
  constexpr double kLeast = 3;  // what WCAG asks for large text; below it nobody reads
  return std::ranges::all_of(std::array{window, panel, field, key}, [this](std::uint32_t behind) { return contrast(text, behind) >= kLeast; });
}

// Well-known palettes of editors and terminals, each on the parts of a desktop.
const std::vector<ColourScheme> &ready_schemes() {
  static const std::vector<ColourScheme> kReady{
      {"Nexo", 0x14122b, 0x1f1c40, 0x0e0c20, 0x2a2656, 0xebe9ff, 0x8b5cf6},
      {"Ocean", 0x0d1f2d, 0x142c3e, 0x081621, 0x1c3a51, 0xe3f2fb, 0x2bb3d6},
      {"Forest", 0x17211a, 0x1f2d23, 0x101812, 0x2a3d30, 0xe6f0e6, 0x6bbf59},
      {"Cherry", 0x24121a, 0x321a25, 0x1a0c12, 0x442433, 0xfde8ef, 0xff5c8a},
      {"Dracula", 0x282a36, 0x313442, 0x21222c, 0x44475a, 0xf8f8f2, 0xbd93f9},
      {"Gruvbox", 0x282828, 0x32302f, 0x1d2021, 0x3c3836, 0xebdbb2, 0xfe8019},
      {"Catppuccin", 0x1e1e2e, 0x28283d, 0x181825, 0x313244, 0xcdd6f4, 0xcba6f7},
      {"Tokyo Night", 0x1a1b26, 0x222436, 0x16161e, 0x292e42, 0xc0caf5, 0x7aa2f7},
      {"Solarized", 0xfdf6e3, 0xfffbf0, 0xeee8d5, 0xfffdf6, 0x45585f, 0x268bd2},
      {"Coffee", 0xf3ebe1, 0xfbf6ef, 0xe8dccd, 0xfffaf3, 0x3b2a1e, 0xa8612d},
      {"Mint", 0xe9f5ef, 0xf6fcf9, 0xd9ebe2, 0xffffff, 0x17352a, 0x17976a},
      {"Lavender", 0xf0edfa, 0xfaf8ff, 0xe3def3, 0xffffff, 0x2c2545, 0x7a5be0}};
  return kReady;
}

std::string rgb_text(std::uint32_t rgb) {
  std::array<char, sizeof "#rrggbb"> out{};
  std::snprintf(out.data(), out.size(), "#%06x", static_cast<unsigned>(rgb & 0xFFFFFFU));
  return out.data();
}

std::string scheme_text(const ColourScheme &scheme) {
  std::string out = "{\n  // Made by NexoSettings: only colours.\n  \"name\": \"" + plain_name(scheme.name) + "\",\n  \"palette\": {\n";
  for (const Part &part : kParts) out += std::string("    \"") + part.name + "\": \"" + rgb_text(scheme.*part.colour) + "\"" + (&part == &kParts.back() ? "\n" : ",\n");
  // What lies between the colours that were chosen. Dark lips below keys, and light above.
  const bool dark = scheme.is_dark();
  const std::string lip = dark ? "#000000 45% on button" : "ink 24% on button", light = dark ? "#ffffff 9% on button" : "#ffffff 80% on button";
  out += "  },\n  \"accent\": \"main\",\n  \"colors\": {\n"
         "    \"ground\": \"window\",\n    \"hover\": \"ink 7% on window\",\n    \"plane\": \"panel\",\n    \"line\": \"ink 13% on panel\",\n"
         "    \"key\": \"button\",\n    \"key-edge\": \"ink 18% on button\",\n    \"key-lip\": \"" + lip + "\",\n    \"key-highlight\": \"" + light + "\",\n"
         "    \"key-hover\": \"ink 7% on button\",\n"
         "    \"well\": \"field\",\n    \"well-edge\": \"ink 20% on field\",\n    \"well-inset\": \"#000000 12% on field\",\n"
         "    \"text\": \"ink\",\n    \"text-secondary\": \"ink 82% on window\",\n    \"text-muted\": \"ink 66% on window\",\n"
         "    \"tooltip\": \"ink\",\n    \"tooltip-text\": \"window\"\n  }\n}\n";
  return out;
}

std::optional<ColourScheme> read_scheme(std::string_view text) {
  ColourScheme out;
  const auto name = text_of(text, "name");
  if (!name) return std::nullopt;
  out.name = *name;
  for (const Part &part : kParts) {
    const auto value = text_of(text, part.name);
    const auto rgb = value ? read_rgb(*value) : std::nullopt;
    if (!rgb) return std::nullopt;
    out.*part.colour = *rgb;
  }
  return out;
}

std::optional<ColourScheme> read_kde_scheme(std::string_view text) {
  ColourScheme out;
  unsigned found = 0;
  std::string_view group;
  const auto take = [&](std::string_view value, std::uint32_t ColourScheme::*part, unsigned bit) {
    if (const auto rgb = kde_colour(value)) {
      out.*part = *rgb;
      found |= bit;
    }
  };
  enum : unsigned { Window = 1, View = 2, Key = 4, Text = 8, Accent = 16, All = 31 };
  while (!text.empty()) {
    const auto end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    while (line.ends_with('\r') || line.ends_with(' ')) line.remove_suffix(1);
    if (line.starts_with('[')) {
      group = line;
      continue;
    }
    const auto equals = line.find('=');
    if (equals == std::string_view::npos) continue;
    const std::string_view key = line.substr(0, equals), value = line.substr(equals + 1);
    if (group == "[General]" && key == "Name") out.name = value;
    if (group == "[Colors:Window]" && key == "BackgroundNormal") take(value, &ColourScheme::window, Window);
    if (group == "[Colors:Window]" && key == "ForegroundNormal") take(value, &ColourScheme::text, Text);
    if (group == "[Colors:View]" && key == "BackgroundNormal") take(value, &ColourScheme::field, View);
    if (group == "[Colors:Button]" && key == "BackgroundNormal") take(value, &ColourScheme::key, Key);
    if (group == "[Colors:Selection]" && key == "BackgroundNormal") take(value, &ColourScheme::accent, Accent);
  }
  if (found != All) return std::nullopt;
  // KDE has no colour for cards: half the way to the keys, as there.
  const auto half = [](std::uint32_t a, std::uint32_t b) { return ((a ^ b) & 0xFEFEFEU) / 2 + (a & b); };
  out.panel = half(out.window, out.key);
  return out;
}

std::string scheme_id(const ColourScheme &scheme) {
  std::string out(kSchemePrefix);
  constexpr std::size_t kLongest = 40;
  for (const char c : scheme.name) {
    if (out.size() >= kLongest) break;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    else if (c >= 'A' && c <= 'Z') out += static_cast<char>(c - 'A' + 'a');
    else if (out.back() != '-') out += '-';
  }
  if (out.back() != '-') out += '-';
  std::uint32_t sum = 2166136261U;  // FNV-1a
  for (const char c : scheme_text(scheme)) sum = (sum ^ static_cast<unsigned char>(c)) * 16777619U;
  return out + rgb_text(sum).substr(1);
}

std::vector<SavedScheme> schemes_in(const fs::path &folder) {
  std::vector<SavedScheme> out;
  std::error_code error;
  for (const fs::directory_entry &entry : fs::directory_iterator(folder, error)) {
    std::string name = entry.path().filename().string();
    if (!is_scheme_id(name) || !name.ends_with(kSuffix)) continue;
    const auto text = contents(entry.path());
    auto scheme = text ? read_scheme(*text) : std::nullopt;
    if (!scheme) continue;
    name.resize(name.size() - kSuffix.size());
    out.push_back({name, std::move(*scheme)});
  }
  std::ranges::sort(out, {}, [](const SavedScheme &s) { return std::pair(s.scheme.name, s.id); });
  return out;
}

bool save_scheme(const fs::path &folder, const ColourScheme &scheme) {
  if (folder.empty()) return false;
  std::error_code error;
  fs::create_directories(folder, error);
  return write_file(folder / (scheme_id(scheme) + std::string(kSuffix)), scheme_text(scheme));
}

void remove_scheme(const fs::path &folder, const std::string &id) {
  std::error_code error;
  if (is_scheme_id(id) && id.find('/') == std::string::npos) fs::remove(folder / (id + std::string(kSuffix)), error);
}

}  // namespace nde
