// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "colour_profile.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>

#include "apps.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

// The numbers are those of the ICC's specification (ICC.1), and all are big endian.
constexpr std::size_t kHeader = 128, kTagEntry = 12, kMostTags = 1024;
constexpr std::size_t kClassAt = 12, kSpaceAt = 16, kMarkAt = 36;
constexpr std::size_t kMostBytes = 4 * 1024 * 1024;
constexpr std::size_t kChannels = 3, kFormulaPoints = 256;
constexpr double kFullLight = 65535;

// Part of a file, which may be shorter than it says.
class Bytes {
 public:
  explicit Bytes(std::string_view bytes) : bytes_(bytes) {}

  std::optional<std::uint32_t> number(std::size_t at, std::size_t size) const {
    if (at > bytes_.size() || size > bytes_.size() - at) return std::nullopt;
    std::uint32_t out = 0;
    for (std::size_t i = 0; i < size; ++i) out = out << 8 | static_cast<unsigned char>(bytes_[at + i]);
    return out;
  }
  std::optional<std::uint32_t> u8(std::size_t at) const { return number(at, 1); }
  std::optional<std::uint32_t> u16(std::size_t at) const { return number(at, 2); }
  std::optional<std::uint32_t> u32(std::size_t at) const { return number(at, 4); }
  std::optional<double> fixed(std::size_t at) const {  // s15Fixed16Number
    const auto raw = u32(at);
    constexpr double kOne = 65536;
    if (!raw) return std::nullopt;
    return static_cast<double>(static_cast<std::int32_t>(*raw)) / kOne;
  }
  bool has(std::size_t at, std::string_view word) const { return part(at, word.size()) == word; }
  std::string_view part(std::size_t at, std::size_t size) const {  // "" unless all of it is there
    return at <= bytes_.size() && size <= bytes_.size() - at ? bytes_.substr(at, size) : std::string_view();
  }

 private:
  std::string_view bytes_;
};

// "" if there is none; nullopt if it isn't where the file says.
std::optional<std::string_view> tag(const Bytes &all, std::string_view name) {
  const std::optional<std::uint32_t> count = all.u32(kHeader);
  if (!count || *count > kMostTags || (*count > 0 && all.part(kHeader + 4, *count * kTagEntry).empty())) return std::nullopt;
  for (std::size_t i = 0; i < *count; ++i) {
    const std::size_t at = kHeader + 4 + i * kTagEntry;
    if (!all.has(at, name)) continue;
    const std::string_view found = all.part(all.u32(at + 4).value_or(0), all.u32(at + 8).value_or(0));
    return found.empty() ? std::nullopt : std::optional(found);
  }
  return std::string_view();
}

void append_utf8(std::string &out, std::uint32_t letter) {
  constexpr std::uint32_t kLow = 0x3F, kMore = 0x80;
  const auto put = [&out](std::uint32_t byte) { out += static_cast<char>(static_cast<unsigned char>(byte)); };
  if (letter < 0x80) return put(letter);
  if (letter < 0x800) {
    put(0xC0 | letter >> 6);
  } else {
    if (letter < 0x10000) {
      put(0xE0 | letter >> 12);
    } else {
      put(0xF0 | letter >> 18);
      put(kMore | (letter >> 12 & kLow));
    }
    put(kMore | (letter >> 6 & kLow));
  }
  put(kMore | (letter & kLow));
}

std::string from_utf16(const Bytes &text, std::size_t size) {
  std::string out;
  constexpr std::uint32_t kUnknown = 0xFFFD;
  for (std::size_t at = 0; at + 2 <= size; at += 2) {
    std::uint32_t letter = text.u16(at).value_or(0);
    if (letter == 0) break;
    if (letter >= 0xD800 && letter < 0xE000) {  // half of a pair
      const std::uint32_t second = letter < 0xDC00 && at + 4 <= size ? text.u16(at + 2).value_or(0) : 0;
      if (second >= 0xDC00 && second < 0xE000) {
        letter = 0x10000 + ((letter - 0xD800) << 10) + (second - 0xDC00);
        at += 2;
      } else {
        letter = kUnknown;
      }
    }
    append_utf8(out, letter);
  }
  return out;
}

std::string name_in(std::string_view tag) {
  constexpr std::size_t kLongest = 200;
  const Bytes text(tag);
  std::string out;
  if (text.has(0, "desc")) {  // version 2: ASCII
    const std::string_view ascii = text.part(12, std::min<std::size_t>(text.u32(8).value_or(0), kLongest));
    out = ascii.substr(0, ascii.find('\0'));
    for (char &c : out)
      if (static_cast<unsigned char>(c) >= 0x80) c = '?';
  } else if (text.has(0, "mluc") && text.u32(8).value_or(0) > 0) {  // version 4: the first language
    const std::size_t size = std::min<std::size_t>(text.u32(20).value_or(0), 2 * kLongest);
    out = from_utf16(Bytes(text.part(text.u32(24).value_or(0), size)), size);
  }
  std::erase_if(out, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
  return out;
}

using Curves = std::array<std::vector<std::uint16_t>, kChannels>;

std::optional<Curves> table_curves(const Bytes &tag) {
  constexpr std::size_t kData = 18;
  const std::size_t channels = tag.u16(12).value_or(0), points = tag.u16(14).value_or(0), size = tag.u16(16).value_or(0);
  if ((channels != 1 && channels != kChannels) || points < 2 || (size != 1 && size != 2)) return std::nullopt;
  Curves out;
  for (std::size_t c = 0; c < kChannels; ++c)
    for (std::size_t i = 0; i < points; ++i) {
      const auto value = tag.number(kData + ((channels == 1 ? 0 : c) * points + i) * size, size);
      if (!value) return std::nullopt;
      constexpr std::uint32_t kToWide = 257;  // 255 becomes 65535
      out[c].push_back(static_cast<std::uint16_t>(size == 1 ? *value * kToWide : *value));
    }
  return out;
}

std::optional<Curves> formula_curves(const Bytes &tag) {
  Curves out;
  for (std::size_t c = 0; c < kChannels; ++c) {
    constexpr std::size_t kData = 12, kNumbers = 3 * 4;
    const auto gamma = tag.fixed(kData + c * kNumbers), least = tag.fixed(kData + c * kNumbers + 4),
               most = tag.fixed(kData + c * kNumbers + 8);
    if (!gamma || !least || !most || *gamma <= 0 || *least < 0 || *most > 1 || *least >= *most) return std::nullopt;
    for (std::size_t i = 0; i < kFormulaPoints; ++i) {
      const double x = static_cast<double>(i) / (kFormulaPoints - 1);
      out[c].push_back(static_cast<std::uint16_t>(std::lround((*least + (*most - *least) * std::pow(x, *gamma)) * kFullLight)));
    }
  }
  return out;
}

// A monitor that stays dark can't be used to choose another profile.
bool shows_something(const Curves &curves) {
  constexpr std::uint16_t kLeastLight = 65535 / 5;
  return std::ranges::all_of(curves, [](const auto &curve) { return curve.back() >= kLeastLight && curve.front() < curve.back(); });
}

}  // namespace

std::optional<ColourProfile> read_colour_profile(std::string_view bytes) {
  const Bytes all(bytes);
  if (bytes.size() > kMostBytes || !all.has(kMarkAt, "acsp") || !all.has(kClassAt, "mntr") || !all.has(kSpaceAt, "RGB "))
    return std::nullopt;
  ColourProfile out;
  const auto name = tag(all, "desc"), calibration = tag(all, "vcgt");
  if (!name || !calibration) return std::nullopt;
  out.name = name_in(*name);
  if (calibration->empty()) return out;
  const Bytes gamma(*calibration);
  if (!gamma.has(0, "vcgt")) return std::nullopt;
  const auto kind = gamma.u32(8);
  std::optional<Curves> curves;
  if (kind == 0U) curves = table_curves(gamma);
  else if (kind == 1U) curves = formula_curves(gamma);
  if (!curves || !shows_something(*curves)) return std::nullopt;
  out.curves = std::move(*curves);
  return out;
}

std::optional<std::string> load_colour_profile(const fs::path &file) {
  std::error_code error;
  if (!fs::is_regular_file(file, error)) return std::nullopt;  // reading a pipe could take forever
  const std::uintmax_t size = fs::file_size(file, error);
  if (error || size > kMostBytes) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  std::string out(static_cast<std::size_t>(size), '\0');
  if (!in.read(out.data(), static_cast<std::streamsize>(size))) return std::nullopt;
  return out;
}

std::vector<std::uint16_t> resampled(const std::vector<std::uint16_t> &curve, std::size_t size) {
  std::vector<std::uint16_t> out(size);
  if (curve.empty()) return out;
  for (std::size_t i = 0; i < size; ++i) {
    const double at = size > 1 ? static_cast<double>(i) * static_cast<double>(curve.size() - 1) / static_cast<double>(size - 1)
                               : static_cast<double>(curve.size() - 1);
    const auto below = std::min(static_cast<std::size_t>(at), curve.size() - 1);
    const std::size_t above = std::min(below + 1, curve.size() - 1);
    const double part = at - static_cast<double>(below);
    out[i] = static_cast<std::uint16_t>(std::lround(curve[below] * (1 - part) + curve[above] * part));
  }
  return out;
}

std::vector<FoundProfile> find_colour_profiles() {
  constexpr std::size_t kMostFiles = 500;
  std::vector<fs::path> folders;
  for (const fs::path &data : data_folders()) {
    folders.push_back(data / "icc");
    folders.push_back(data / "color" / "icc");
  }
  std::vector<FoundProfile> out;
  std::size_t looked_at = 0;
  for (const fs::path &folder : folders) {
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error);
         !error && it != fs::recursive_directory_iterator() && looked_at < kMostFiles; it.increment(error)) {
      std::string ending = it->path().extension().string();
      std::ranges::transform(ending, ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
      if (ending != ".icc" && ending != ".icm") continue;
      ++looked_at;
      const auto bytes = load_colour_profile(it->path());
      const auto profile = bytes ? read_colour_profile(*bytes) : std::nullopt;
      if (profile) out.push_back({it->path(), profile->name.empty() ? it->path().stem().string() : profile->name});
    }
  }
  std::ranges::stable_sort(out, {}, &FoundProfile::name);
  return out;
}

fs::path keep_colour_profile(const fs::path &file) {
  const auto bytes = load_colour_profile(file);
  if (!bytes || !read_colour_profile(*bytes)) return {};
  const fs::path folder = data_folders().front() / "icc";
  constexpr int kMostNames = 1000;
  for (int i = 1; i < kMostNames; ++i) {
    // The ending of others, such as .txt, would hide it.
    const fs::path here = folder / (file.stem().string() + (i == 1 ? "" : " " + std::to_string(i)) + ".icc");
    std::error_code error;
    if (load_colour_profile(here) == bytes) return here;  // it was added before
    if (fs::exists(fs::symlink_status(here, error))) continue;
    fs::create_directories(folder, error);
    return write_file(here, *bytes) ? here : fs::path();
  }
  return {};
}

}  // namespace nde
