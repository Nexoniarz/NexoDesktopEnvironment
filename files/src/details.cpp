// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "details.hpp"

#include <fcntl.h>
#include <sys/stat.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <system_error>

#include "picture_size.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kPart = 256 * 1024;  // that is read at once

std::string lower_ending(const fs::path &file) {
  std::string out = file.extension().string();
  if (out.size() < 2) return {};
  out.erase(0, 1);
  std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

class Counting {
 public:
  explicit Counting(TreeDetails &out) : out_(out) {}

  // `asked`: the user has pointed at it, so it isn't one of the things in it.
  void add(const fs::path &file, bool asked) {
    struct stat info {};
    if (lstat(file.c_str(), &info) != 0) return;
    constexpr std::uint64_t kBlock = 512;  // st_blocks are always so large
    const bool again = info.st_nlink > 1 && !S_ISDIR(info.st_mode) && !seen_.emplace(info.st_dev, info.st_ino).second;
    if (!again) out_.on_disk += static_cast<std::uint64_t>(info.st_blocks) * kBlock;
    if (!asked && file.filename().native().starts_with('.')) ++out_.hidden;
    if (S_ISDIR(info.st_mode)) {
      if (!asked) ++out_.folders;
      return;
    }
    if (S_ISLNK(info.st_mode)) ++out_.links;
    ++out_.files;
    if (!S_ISREG(info.st_mode)) return;
    const TreeDetails::Named it{file, static_cast<std::uint64_t>(info.st_size), static_cast<std::int64_t>(info.st_mtime)};
    out_.bytes += it.bytes;
    if (out_.largest.path.empty() || it.bytes > out_.largest.bytes) out_.largest = it;
    if (out_.newest.path.empty() || it.time > out_.newest.time) out_.newest = it;
    if (const std::string ending = lower_ending(file); !ending.empty()) ++out_.endings[ending];
  }

 private:
  TreeDetails &out_;
  std::set<std::pair<dev_t, ino_t>> seen_;
};

std::int64_t created_at(const fs::path &file) {
#if defined(NDE_HAS_STATX)
  struct statx info {};
  if (statx(AT_FDCWD, file.c_str(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &info) == 0 && (info.stx_mask & STATX_BTIME) != 0)
    return static_cast<std::int64_t>(info.stx_btime.tv_sec);
#elif defined(NDE_HAS_BIRTHTIME)
  struct stat info {};
  if (lstat(file.c_str(), &info) == 0) return std::max<std::int64_t>(static_cast<std::int64_t>(info.st_birthtime), 0);
#else
  static_cast<void>(file);
#endif
  return 0;
}

// Nothing for large ones, which take long, and for what has a NUL and is no text.
std::optional<std::uint64_t> lines_of(const fs::path &file, const std::atomic<bool> &stop) {
  constexpr std::uintmax_t kMost = 64 * 1024 * 1024;
  std::error_code error;
  if (fs::file_size(file, error) > kMost || error) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  std::string part(kPart, '\0');
  std::uint64_t lines = 0;
  char last = '\n';
  while (in && !stop) {
    in.read(part.data(), static_cast<std::streamsize>(part.size()));
    const std::string_view got(part.data(), static_cast<std::size_t>(in.gcount()));
    if (got.empty()) break;
    if (got.find('\0') != std::string_view::npos) return std::nullopt;
    lines += static_cast<std::uint64_t>(std::ranges::count(got, '\n'));
    last = got.back();
  }
  if (in.bad() || !in.eof()) return std::nullopt;
  return lines + (last == '\n' ? 0 : 1);
}

template <class Number>
Number number_of(std::string_view text) {
  Number out{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc() && end == text.data() + text.size() && out >= Number{} ? out : Number{};
}

double fraction_of(std::string_view text) {  // "30000/1001"
  const std::size_t line = text.find('/');
  if (line == std::string_view::npos) return number_of<double>(text);
  const double below = number_of<double>(text.substr(line + 1));
  return below > 0 ? number_of<double>(text.substr(0, line)) / below : 0;
}

// FIPS 180-4.
class Sha256 {
 public:
  void add(std::string_view bytes) {
    length_ += bytes.size();
    while (!bytes.empty()) {
      const std::size_t take = std::min(bytes.size(), block_.size() - filled_);
      std::ranges::copy(bytes.substr(0, take), block_.begin() + static_cast<std::ptrdiff_t>(filled_));
      filled_ += take;
      bytes.remove_prefix(take);
      if (filled_ == block_.size()) {
        mix();
        filled_ = 0;
      }
    }
  }

  std::string end() {
    const std::uint64_t bits = length_ * 8;
    constexpr std::size_t kLengthAt = 56;
    add(std::string_view("\x80", 1));
    while (filled_ != kLengthAt) add(std::string_view("\0", 1));
    std::array<char, 8> length{};
    for (std::size_t i = 0; i < length.size(); ++i) length[i] = static_cast<char>(bits >> (56 - 8 * i) & 0xffU);
    add({length.data(), length.size()});
    std::string out;
    for (const std::uint32_t part : state_)
      for (int shift = 28; shift >= 0; shift -= 4) out += "0123456789abcdef"[part >> shift & 0xfU];
    return out;
  }

 private:
  // The fractions of the cube roots of the first 64 primes.
  static constexpr std::array<std::uint32_t, 64> kParts{
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
      0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
      0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
      0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
      0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
      0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

  void mix() {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i)
      for (std::size_t k = 0; k < 4; ++k) w[i] = w[i] << 8 | static_cast<unsigned char>(block_[4 * i + k]);
    for (std::size_t i = 16; i < w.size(); ++i) {
      const std::uint32_t a = w[i - 15], b = w[i - 2];
      w[i] = w[i - 16] + (std::rotr(a, 7) ^ std::rotr(a, 18) ^ a >> 3) + w[i - 7] + (std::rotr(b, 17) ^ std::rotr(b, 19) ^ b >> 10);
    }
    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t i = 0; i < w.size(); ++i) {
      const std::uint32_t one = h + (std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25)) + ((e & f) ^ (~e & g)) + kParts[i] + w[i];
      const std::uint32_t two = (std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      h = g, g = f, f = e, e = d + one, d = c, c = b, b = a, a = one + two;
    }
    const std::array<std::uint32_t, 8> now{a, b, c, d, e, f, g, h};
    for (std::size_t i = 0; i < state_.size(); ++i) state_[i] += now[i];
  }

  // The fractions of the square roots of the first 8 primes.
  std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<char, 64> block_{};
  std::size_t filled_ = 0;
  std::uint64_t length_ = 0;
};

}  // namespace

TreeDetails look_through(const std::vector<fs::path> &files, const std::atomic<bool> &stop) {
  TreeDetails out;
  Counting counting(out);
  for (const fs::path &file : files) {
    counting.add(file, true);
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(file, error))) continue;
    // By hand, as the recursive iterator keeps to itself what it couldn't read.
    std::vector<fs::path> waiting{file};
    while (!waiting.empty() && !stop) {
      const fs::path folder = std::move(waiting.back());
      waiting.pop_back();
      fs::directory_iterator it(folder, error);
      if (error) {
        ++out.unread;
        continue;
      }
      for (; !error && it != fs::directory_iterator() && !stop; it.increment(error)) {
        counting.add(it->path(), false);
        std::error_code kind;
        if (fs::is_directory(it->symlink_status(kind))) waiting.push_back(it->path());
      }
    }
  }
  return out;
}

std::vector<std::pair<std::string, std::uint64_t>> most_common(const TreeDetails &tree, std::size_t count) {
  std::vector<std::pair<std::string, std::uint64_t>> out(tree.endings.begin(), tree.endings.end());
  std::ranges::stable_sort(out, std::ranges::greater(), &std::pair<std::string, std::uint64_t>::second);
  if (out.size() > count) out.resize(count);
  return out;
}

std::optional<nde::Mount> mount_of(const fs::path &path, const std::vector<nde::Mount> &mounts) {
  std::optional<nde::Mount> out;
  std::size_t best = 0;
  for (const nde::Mount &mount : mounts) {
    const fs::path place(mount.place);
    const auto [end, rest] = std::ranges::mismatch(place, path);
    if (end != place.end() || mount.place.size() < best) continue;
    best = mount.place.size();  // of two in the same place the later one is seen
    out = mount;
  }
  return out;
}

std::string machine_of(std::string_view head) {
  constexpr std::size_t kClass = 4, kOrder = 5, kMachine = 18;
  if (!head.starts_with("\x7f" "ELF") || head.size() < kMachine + 2) return {};
  const auto byte = [head](std::size_t at) { return static_cast<unsigned>(static_cast<unsigned char>(head[at])); };
  const bool big = byte(kOrder) == 2, wide = byte(kClass) == 2;
  const unsigned machine = big ? byte(kMachine) << 8 | byte(kMachine + 1) : byte(kMachine + 1) << 8 | byte(kMachine);
  switch (machine) {  // by the ELF specification
    case 3: return "x86 (32-bit)";
    case 8: return "MIPS";
    case 20: return "PowerPC";
    case 21: return big ? "PowerPC 64" : "PowerPC 64 (LE)";
    case 22: return "S/390";
    case 40: return "ARM (32-bit)";
    case 43: return "SPARC V9";
    case 62: return wide ? "x86-64" : "x32";
    case 183: return "AArch64";
    case 243: return wide ? "RISC-V 64" : "RISC-V 32";
    case 258: return "LoongArch";
    default: return "ELF " + std::to_string(machine);
  }
}

FileDetails look_at(const fs::path &file, const std::string &type, const std::atomic<bool> &stop) {
  FileDetails out;
  out.created = created_at(file);
  std::error_code error;
  const fs::path whole = fs::weakly_canonical(file, error);
  if (!error) out.disk = mount_of(whole, nde::read_mounts());
  if (const fs::space_info space = fs::space(file, error); !error) {
    out.room = space.capacity;
    out.free = space.available;
  }
  if (!fs::is_regular_file(file, error)) return out;
  // The size of a picture may stand behind its other notes, such as a small copy.
  std::string head(type.starts_with("image/") ? kPart : 64, '\0');
  std::ifstream in(file, std::ios::binary);
  in.read(head.data(), static_cast<std::streamsize>(head.size()));
  head.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  out.machine = machine_of(head);
  if (type.starts_with("image/")) out.picture = nde::picture_size(head);
  if (type.starts_with("text/")) out.lines = lines_of(file, stop);
  return out;
}

std::vector<std::string> media_command(const fs::path &file) {
  return {"ffprobe", "-v", "error", "-of", "default=noprint_wrappers=1", "-show_entries",
          "stream=codec_name,codec_type,width,height,sample_rate,channels,avg_frame_rate:stream_disposition=attached_pic:"
          "format=duration,bit_rate:format_tags=title,artist,album,date",
          "file:" + file.string()};  // whatever is in the name, it is no address
}

std::optional<Media> parse_media(const std::string &output) {
  Media out;
  struct Stream {
    std::string codec, type;
    int width = 0, height = 0, rate = 0, channels = 0;
    double frames = 0;
    bool cover = false;
  };
  std::vector<Stream> streams;
  for (std::size_t at = 0; at < output.size();) {
    const std::size_t end = std::min(output.find('\n', at), output.size());
    const std::string_view line = std::string_view(output).substr(at, end - at);
    at = end + 1;
    const std::size_t equals = line.find('=');
    if (equals == std::string_view::npos) continue;
    const std::string_view name = line.substr(0, equals), value = line.substr(equals + 1);
    if (name == "codec_name" || streams.empty()) streams.emplace_back();  // always the first of a stream
    Stream &last = streams.back();
    if (name == "codec_name") last.codec = value;
    else if (name == "codec_type") last.type = value;
    else if (name == "width") last.width = number_of<int>(value);
    else if (name == "height") last.height = number_of<int>(value);
    else if (name == "sample_rate") last.rate = number_of<int>(value);
    else if (name == "channels") last.channels = number_of<int>(value);
    else if (name == "avg_frame_rate") last.frames = fraction_of(value);
    else if (name == "DISPOSITION:attached_pic") last.cover = value == "1";
    else if (name == "duration") out.seconds = number_of<double>(value);
    else if (name == "bit_rate") out.bits = number_of<std::uint64_t>(value);
    else if (name == "TAG:title" || name == "TAG:TITLE") out.title = value;
    else if (name == "TAG:artist" || name == "TAG:ARTIST") out.artist = value;
    else if (name == "TAG:album" || name == "TAG:ALBUM") out.album = value;
    else if (name == "TAG:date" || name == "TAG:DATE") out.year = value;
  }
  for (const Stream &s : streams) {
    if (s.type == "video" && !s.cover && out.video.empty()) {
      out.video = s.codec;
      out.width = s.width;
      out.height = s.height;
      out.frames = s.frames;
    }
    if (s.type == "audio" && out.audio.empty()) {
      out.audio = s.codec;
      out.rate = s.rate;
      out.channels = s.channels;
    }
  }
  if (out.video.empty() && out.audio.empty()) return std::nullopt;
  return out;
}

std::string length_text(double seconds) {
  constexpr double kMost = 1e9;
  if (!(seconds > 0) || seconds > kMost) return {};
  const auto all = static_cast<long>(std::lround(seconds));
  const auto two = [](long n) { return (n < 10 ? "0" : "") + std::to_string(n); };
  const long hours = all / 3600, minutes = all / 60 % 60;
  return (hours > 0 ? std::to_string(hours) + ":" + two(minutes) : std::to_string(minutes)) + ":" + two(all % 60);
}

std::string sha256_of(const fs::path &file, const std::atomic<bool> &stop) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  Sha256 sum;
  std::string part(kPart, '\0');
  while (in && !stop) {
    in.read(part.data(), static_cast<std::streamsize>(part.size()));
    sum.add({part.data(), static_cast<std::size_t>(in.gcount())});
  }
  return stop || in.bad() || !in.eof() ? std::string() : sum.end();
}

}  // namespace nexo
