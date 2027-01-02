// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The language that programs talk to a terminal: letters, control characters
// and sequences (ECMA-48, DEC's and xterm's).
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <climits>
#include <cstdio>
#include <utility>

#include "terminal.hpp"

namespace nexo::vt {

namespace {

constexpr unsigned char kEscape = 0x1b, kBell = 0x07, kCancel = 0x18, kSubstitute = 0x1a;
constexpr std::size_t kLongestString = std::size_t{1} << 20, kLongestPicture = std::size_t{32} << 20;
constexpr std::size_t kLongestTitle = 256, kMostTitles = 16, kLongestAddress = 2048, kMostLinks = 0xffff;
constexpr char32_t kBroken = 0xfffd;  // shown for bytes that aren't UTF-8

std::string text_of(int number) { return std::to_string(number); }

int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// "#rgb", "#rrggbb" and "rgb:r/g/b" with one to four digits for each.
std::optional<std::uint32_t> parse_colour(std::string_view text) {
  std::array<std::string_view, 3> parts;
  if (text.starts_with('#') && (text.size() == 4 || text.size() == 7 || text.size() == 13)) {
    const std::size_t digits = (text.size() - 1) / 3;
    for (std::size_t i = 0; i < 3; ++i) parts[i] = text.substr(1 + i * digits, digits);
  } else if (text.starts_with("rgb:")) {
    text.remove_prefix(4);
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t end = i < 2 ? text.find('/') : text.size();
      if (end == std::string_view::npos) return std::nullopt;
      parts[i] = text.substr(0, end);
      text.remove_prefix(std::min(end + 1, text.size()));
    }
  } else {
    return std::nullopt;
  }
  std::uint32_t rgb = 0;
  for (const std::string_view part : parts) {
    if (part.empty() || part.size() > 4) return std::nullopt;
    unsigned value = 0, most = 0;
    for (const char c : part) {
      const int digit = hex(c);
      if (digit < 0) return std::nullopt;
      value = value * 16 + static_cast<unsigned>(digit);
      most = most * 16 + 15;
    }
    rgb = rgb << 8 | value * 255 / most;
  }
  return rgb;
}

std::string colour_text(std::uint32_t rgb) {
  std::array<char, 24> out{};
  const unsigned r = rgb >> 16 & 0xff, g = rgb >> 8 & 0xff, b = rgb & 0xff;
  const int length = std::snprintf(out.data(), out.size(), "rgb:%02x%02x/%02x%02x/%02x%02x", r, r, g, g, b, b);
  return length < 0 ? std::string() : std::string(out.data());
}

// The folder in "file://host/some%20where"; only of this computer.
std::string folder_of(std::string_view address) {
  constexpr std::string_view kFile = "file://";
  if (!address.starts_with(kFile)) return {};
  address.remove_prefix(kFile.size());
  const std::size_t slash = address.find('/');
  if (slash == std::string_view::npos) return {};
  const std::string_view host = address.substr(0, slash);
  std::array<char, 256> own{};
  if (gethostname(own.data(), own.size() - 1) != 0) own[0] = 0;
  if (!host.empty() && host != "localhost" && host != own.data()) return {};
  address.remove_prefix(slash);
  std::string out;
  for (std::size_t i = 0; i < address.size(); ++i) {
    if (address[i] == '%' && i + 2 < address.size() && hex(address[i + 1]) >= 0 && hex(address[i + 2]) >= 0) {
      out += static_cast<char>(hex(address[i + 1]) * 16 + hex(address[i + 2]));
      i += 2;
    } else {
      out += address[i];
    }
  }
  return out.find('\0') == std::string::npos ? out : std::string();
}

bool is_plain(unsigned char byte) { return byte >= 0x20 && byte < 0x7f; }

}  // namespace

void Terminal::write(std::string_view bytes) {
  std::size_t at = 0;
  while (at < bytes.size()) {
    if (state_ == State::String) {  // pictures are long: all of it at once
      constexpr std::string_view kEnds = "\x1b\x07\x18\x1a";
      const std::size_t end = std::min(bytes.find_first_of(kEnds, at), bytes.size());
      const std::size_t most = string_kind_ == 'P' || string_kind_ == '_' ? kLongestPicture : kLongestString;
      string_ += bytes.substr(at, std::min(end - at, most - std::min(most, string_.size())));
      at = end;
      if (at == bytes.size()) return;
    }
    if (state_ == State::Ground && code_left_ == 0) {
      // Most of what is written is plain text: all of it at once.
      std::size_t end = at;
      while (end < bytes.size() && is_plain(static_cast<unsigned char>(bytes[end]))) ++end;
      if (end > at) {
        if (insert_ || graphics_[static_cast<std::size_t>(charset_)])
          for (std::size_t i = at; i < end; ++i) put(static_cast<unsigned char>(bytes[i]));
        else ascii(bytes.data() + at, end - at);
        at = end;
        continue;
      }
    }
    if (state_ == State::Ground && (static_cast<unsigned char>(bytes[at]) >= 0x80 || code_left_ > 0)) {
      at += utf8(bytes.substr(at));
      continue;
    }
    step(static_cast<unsigned char>(bytes[at++]));
  }
}

// One character, or as much of it as there is. Returns how many bytes it took.
std::size_t Terminal::utf8(std::string_view bytes) {
  std::size_t used = 0;
  if (code_left_ == 0) {
    const auto first = static_cast<unsigned char>(bytes[used++]);
    if (first >= 0xc2 && first < 0xe0) {
      code_ = first & 0x1f;
      code_left_ = 1;
      code_least_ = 0x80;
    } else if (first >= 0xe0 && first < 0xf0) {
      code_ = first & 0x0f;
      code_left_ = 2;
      code_least_ = 0x800;
    } else if (first >= 0xf0 && first < 0xf5) {
      code_ = first & 0x07;
      code_left_ = 3;
      code_least_ = 0x10000;
    } else {
      put(kBroken);
      return used;
    }
  }
  while (code_left_ > 0 && used < bytes.size()) {
    const auto byte = static_cast<unsigned char>(bytes[used]);
    if ((byte & 0xc0) != 0x80) {  // it belongs to something else already
      code_left_ = 0;
      put(kBroken);
      return used;
    }
    code_ = code_ << 6 | (byte & 0x3f);
    --code_left_;
    ++used;
  }
  if (code_left_ > 0) return used;
  const bool good = code_ >= code_least_ && code_ <= 0x10ffff && (code_ < 0xd800 || code_ > 0xdfff);
  put(good ? code_ : kBroken);
  return used;
}

void Terminal::step(unsigned char byte) {
  if (state_ == State::String) {
    if (byte == kEscape) state_ = State::StringEnd;
    else if (byte == kBell) end_string();
    else state_ = State::Ground;  // given up; write() takes everything else
    return;
  }
  if (state_ == State::StringEnd) {
    end_string();
    if (byte == '\\') return;
    state_ = State::Escape;
  }
  if (byte == kEscape) {
    state_ = State::Escape;
    middle_ = 0;
    return;
  }
  if (byte == kCancel || byte == kSubstitute) {
    state_ = State::Ground;
    return;
  }
  if (byte < 0x20) return control(byte);  // also in the middle of a sequence
  switch (state_) {
    case State::Escape:
    case State::EscapeMore: return escape(byte);
    case State::Csi:
    case State::CsiMore: return parameter(byte);
    case State::CsiIgnore:
      if (byte >= 0x40 && byte < 0x7f) state_ = State::Ground;
      return;
    default: return;
  }
}

void Terminal::control(unsigned char byte) {
  switch (byte) {
    case kBell: bell_ = true; break;
    case '\b':
      move_back(1);
      break;
    case '\t':
      if (tab_wraps_ && pending_wrap_) wrap_line();
      next_tab(1);
      break;
    case '\n':
    case '\v':
    case '\f':
      line_feed();
      pending_wrap_ = false;
      if (new_line_) x_ = text_start();
      break;
    case '\r':
      x_ = origin_ ? left_ : text_start();
      pending_wrap_ = false;
      break;
    case 0x0e: charset_ = 1; break;
    case 0x0f: charset_ = 0; break;
    default: break;
  }
}

void Terminal::escape(unsigned char byte) {
  if (byte < 0x30) {
    middle_ = static_cast<char>(byte);
    state_ = State::EscapeMore;
    return;
  }
  state_ = State::Ground;
  if (middle_ == '(' || middle_ == ')') {
    graphics_[middle_ == ')'] = byte == '0';
    return;
  }
  if (middle_ == '#') {
    if (byte != '8') return;  // DECALN: the screen full of E, to adjust a tube
    for (int y = 0; y < rows_; ++y)
      for (Cell &cell : row(y).cells) cell = {.ch = U'E', .fg = 0, .bg = 0, .attributes = 0};
    clear_margins();
    return move_to(0, 0);
  }
  if (middle_ != 0) return;
  switch (byte) {
    case '[':
      state_ = State::Csi;
      numbers_.fill(-1);
      joined_ = 0;
      count_ = 0;
      marker_ = 0;
      break;
    case ']':
    case 'P':
    case 'X':
    case '^':
    case '_':
      state_ = State::String;
      string_kind_ = static_cast<char>(byte);
      string_.clear();
      break;
    case '6':
      if (x_ == left_) {
        if (y_ >= top_ && y_ <= bottom_) shift_columns(left_, top_, bottom_, 1);
      } else if (x_ > 0) {
        --x_;
      }
      pending_wrap_ = false;
      break;
    case '9':
      if (x_ == right_) {
        if (y_ >= top_ && y_ <= bottom_) shift_columns(left_, top_, bottom_, -1);
      } else if (x_ < columns_ - 1) {
        ++x_;
      }
      pending_wrap_ = false;
      break;
    case 'V':
      protection_ = Protection::Iso;
      pen_.attributes |= kProtected;
      break;
    case 'W': pen_.attributes = static_cast<std::uint16_t>(pen_.attributes & ~kProtected); break;
    case '7': save_cursor(); break;
    case '8': restore_cursor(); break;
    case 'D':
      line_feed();
      pending_wrap_ = false;
      break;
    case 'E':
      line_feed();
      x_ = text_start();
      pending_wrap_ = false;
      break;
    case 'H': tabs_[static_cast<std::size_t>(x_)] = true; break;
    case 'M':
      if (y_ == top_) {
        if (between_sides()) scroll_down(top_, bottom_, 1);
      } else if (y_ > 0) {
        --y_;
      }
      pending_wrap_ = false;
      break;
    case 'c':
      reset();
      clear_history();
      break;
    default: break;
  }
}

void Terminal::parameter(unsigned char byte) {
  if (byte >= '0' && byte <= '9') {
    if (state_ == State::CsiMore) {
      state_ = State::CsiIgnore;
      return;
    }
    constexpr int kMost = 65535;
    if (count_ == 0) count_ = 1;
    int &number = numbers_[count_ - 1];
    number = std::min(std::max(number, 0) * 10 + (byte - '0'), kMost);
  } else if (byte == ';' || byte == ':') {
    if (count_ == 0) count_ = 1;
    if (count_ == numbers_.size()) {
      state_ = State::CsiIgnore;
      return;
    }
    if (byte == ':') joined_ |= 1U << count_;
    ++count_;
  } else if (byte >= 0x3c && byte < 0x40) {
    if (count_ > 0 || marker_) state_ = State::CsiIgnore;
    else marker_ = static_cast<char>(byte);
  } else if (byte < 0x30) {
    middle_ = static_cast<char>(byte);
    state_ = State::CsiMore;
  } else if (byte < 0x7f) {
    state_ = State::Ground;
    csi(byte);
  }
}

int Terminal::number(std::size_t i, int otherwise) const { return numbers_[i] > 0 ? numbers_[i] : otherwise; }

void Terminal::csi(unsigned char byte) {
  const int one = number(0, 1);
  if (middle_) return other_command(byte);
  bool keep = protection_ == Protection::Iso;
  if (marker_ == '?') {
    if (byte == 'h' || byte == 'l')
      for (std::size_t i = 0; i < count_; ++i) set_mode(numbers_[i], byte == 'h');
    else if (byte == 's')
      for (std::size_t i = 0; i < count_; ++i) saved_modes_[numbers_[i]] = mode_state(numbers_[i]) == 1;
    else if (byte == 'r')
      for (std::size_t i = 0; i < count_; ++i) {
        const auto saved = saved_modes_.find(numbers_[i]);
        if (saved != saved_modes_.end()) set_mode(numbers_[i], saved->second);
      }
    else if (byte == 'n') report_state(numbers_[0]);
    else if (byte == 'S') report_graphics();
    else if (byte == 'J' || byte == 'K') marker_ = 0;
    keep = protection_ == Protection::Dec;
    if (marker_) return;
  }
  if (marker_ == '>') {
    if (byte == 'c') reply_ += "\x1b[>41;10;0c";
    else if (byte == 'q') reply_ += "\x1bP>|NexoTerminal(" NEXO_TERMINAL_VERSION ")\x1b\\";
    return;
  }
  if (marker_) return;
  switch (byte) {
    case '@':
    case 'P':
      if (between_sides()) shift_columns(x_, y_, y_, byte == '@' ? one : -one);
      break;
    case 'X': erase(y_, x_, x_ + std::min(one, columns_), keep); break;
    case 'A':
    case 'F':
      y_ = std::max(y_ - one, y_ >= top_ ? top_ : 0);
      if (byte == 'F') x_ = text_start();
      break;
    case 'e': y_ = std::min(y_ + one, rows_ - 1); break;
    case 'B':
    case 'E':
      y_ = std::min(y_ + one, y_ <= bottom_ ? bottom_ : rows_ - 1);
      if (byte == 'E') x_ = text_start();
      break;
    case 'C': x_ = std::min(x_ + one, text_end() - 1); break;
    case 'a': x_ = std::min(x_ + one, columns_ - 1); break;
    case 'D': return move_back(one);
    case 'G':
    case '`': move_to(one - 1 + (origin_ ? left_ : 0), y_); break;
    case 'd': move_to(x_, one - 1 + (origin_ ? top_ : 0)); break;
    case 'H':
    case 'f': move_to(number(1, 1) - 1 + (origin_ ? left_ : 0), one - 1 + (origin_ ? top_ : 0)); break;
    case 'I': next_tab(one); break;
    case 'Z': next_tab(-one); break;
    case 'J':
      switch (std::max(numbers_[0], 0)) {
        case 0:
          erase(y_, x_, columns_, keep);
          erase_rows(y_ + 1, rows_, keep);
          break;
        case 1:
          erase_rows(0, y_, keep);
          erase(y_, 0, x_ + 1, keep);
          break;
        case 2:
          erase_rows(0, rows_, keep);
          std::erase_if(placements_[alternate_], [this](const Placement &p) { return row_of(p) + p.rows > 0; });
          break;
        case 3: clear_history(); break;
        default: break;
      }
      break;
    case 'K':
      switch (std::max(numbers_[0], 0)) {
        case 0: erase(y_, x_, columns_, keep); break;
        case 1: erase(y_, 0, x_ + 1, keep); break;
        case 2: erase(y_, 0, columns_, keep); break;
        default: break;
      }
      break;
    case 'L':
    case 'M':
      if (y_ < top_ || y_ > bottom_ || !between_sides()) break;
      if (byte == 'L') scroll_down(y_, bottom_, one);
      else scroll_up(y_, bottom_, one, false);  // deleted lines don't go into the history
      x_ = left_;
      break;
    case 'S': scroll_up(top_, bottom_, one); break;
    case 'T':
      if (count_ <= 1) scroll_down(top_, bottom_, one);
      break;
    case 'b':
      if (last_)
        for (int i = std::min(one, columns_ * rows_); i > 0; --i) put(last_);
      return;  // without what is below
    case 'c':
      if (numbers_[0] <= 0) reply_ += habits_.images ? "\x1b[?64;4;6;21;22;28c" : "\x1b[?64;6;21;22;28c";  // a VT420: Sixel, selective erasing, side margins, colours, rectangles
      return;
    case 'g':
      if (numbers_[0] == 3) tabs_.assign(tabs_.size(), false);
      else if (numbers_[0] <= 0) tabs_[static_cast<std::size_t>(x_)] = false;
      return;
    case 'h':
    case 'l':
      for (std::size_t i = 0; i < count_; ++i) {
        if (numbers_[i] == 4) insert_ = byte == 'h';
        if (numbers_[i] == 20) new_line_ = byte == 'h';
      }
      return;
    case 'm': return style();
    case 'n':
      if (numbers_[0] == 5) reply_ += "\x1b[0n";
      if (numbers_[0] == 6)
        reply_ += "\x1b[" + text_of(y_ + 1 - (origin_ ? top_ : 0)) + ";" +
                  text_of(x_ + 1 - (origin_ ? left_ : 0)) + "R";
      return;
    case 'r': {
      const int top = one - 1, bottom = std::min(number(1, rows_), rows_) - 1;
      if (top >= bottom) return;
      top_ = top;
      bottom_ = bottom;
      move_to(0, 0);
      break;
    }
    case 's': {
      if (!side_margins_) return save_cursor();
      const int left = one - 1, right = std::min(number(1, columns_), columns_) - 1;
      if (left >= right) return;
      left_ = left;
      right_ = right;
      move_to(0, 0);
      break;
    }
    case 'u': return restore_cursor();
    case 't': return window_command();
    default: return;
  }
  pending_wrap_ = false;
}

// The colour after 38 or 48 at `i`, which goes to the last number that belongs to it.
Colour Terminal::read_colour(std::size_t &i) const {
  constexpr Colour kNone = ~Colour{0};
  const auto at = [this](std::size_t k) { return k < count_ ? static_cast<std::uint32_t>(std::max(numbers_[k], 0)) : 0U; };
  const auto rgb = [&](std::size_t k) {
    const std::uint32_t r = at(k), g = at(k + 1), b = at(k + 2);
    return r > 255 || g > 255 || b > 255 ? kNone : direct(r << 16 | g << 8 | b);
  };
  const std::size_t start = i + 1;
  std::size_t end = start;
  while (end < count_ && joined_ >> end & 1U) ++end;
  if (end > start) {  // 38:5:n, 38:2:r:g:b, or 38:2:space:r:g:b
    i = end - 1;
    if (at(start) == 5 && end - start >= 2) return at(start + 1) > 255 ? kNone : indexed(at(start + 1));
    if (at(start) == 2 && end - start >= 4) return rgb(end - start == 4 ? start + 1 : start + 2);
    return kNone;
  }
  if (at(start) == 5) {
    i = start + 1;
    return at(start + 1) > 255 ? kNone : indexed(at(start + 1));
  }
  if (at(start) == 2) {
    i = start + 3;
    return rgb(start + 1);
  }
  i = start;
  return kNone;
}

void Terminal::style() {
  const auto set = [this](std::uint16_t bits, bool on) {
    pen_.attributes = static_cast<std::uint16_t>(on ? pen_.attributes | bits : pen_.attributes & ~bits);
  };
  const auto underline = [&](Underline kind) {
    set(kUnderlineBits, false);
    set(static_cast<std::uint16_t>(static_cast<unsigned>(kind) << kUnderlineShift), true);
  };
  const auto plain = [this] { pen_ = {.attributes = static_cast<std::uint16_t>(pen_.attributes & kProtected), .link = pen_.link}; };
  if (count_ == 0) plain();
  for (std::size_t i = 0; i < count_; ++i) {
    const int n = std::max(numbers_[i], 0);
    switch (n) {
      case 0: plain(); break;
      case 1: set(kBold, true); break;
      case 2: set(kDim, true); break;
      case 3: set(kItalic, true); break;
      case 4: {
        int kind = 1;
        if (i + 1 < count_ && joined_ >> (i + 1) & 1U) kind = std::max(numbers_[++i], 0);
        underline(kind <= 5 ? static_cast<Underline>(kind) : Underline::Single);
        break;
      }
      case 5:
      case 6: set(kBlink, true); break;
      case 7: set(kInverse, true); break;
      case 8: set(kInvisible, true); break;
      case 9: set(kStrike, true); break;
      case 21: underline(Underline::Double); break;
      case 22: set(kBold | kDim, false); break;
      case 23: set(kItalic, false); break;
      case 24: underline(Underline::Off); break;
      case 25: set(kBlink, false); break;
      case 27: set(kInverse, false); break;
      case 28: set(kInvisible, false); break;
      case 29: set(kStrike, false); break;
      case 38:
      case 48:
      case 58: {  // the last is the colour of underlines: read, as its numbers mean other things
        const Colour colour = read_colour(i);
        if (colour == ~Colour{0}) break;
        if (n == 38) pen_.fg = colour;
        if (n == 48) pen_.bg = colour;
        break;
      }
      case 39: pen_.fg = kDefaultColour; break;
      case 49: pen_.bg = kDefaultColour; break;
      case 53: set(kOverline, true); break;
      case 55: set(kOverline, false); break;
      default:
        if (n >= 30 && n < 38) pen_.fg = indexed(static_cast<std::uint32_t>(n - 30));
        else if (n >= 40 && n < 48) pen_.bg = indexed(static_cast<std::uint32_t>(n - 40));
        else if (n >= 90 && n < 98) pen_.fg = indexed(static_cast<std::uint32_t>(n - 90 + 8));
        else if (n >= 100 && n < 108) pen_.bg = indexed(static_cast<std::uint32_t>(n - 100 + 8));
    }
    while (i + 1 < count_ && joined_ >> (i + 1) & 1U) ++i;  // parts of something unknown
  }
}

void Terminal::set_mode(int mode, bool on) {
  const auto mouse = [&](MouseMode wanted) {
    if (on) mouse_ = wanted;
    else if (mouse_ == wanted) mouse_ = MouseMode::Off;
  };
  const auto format = [&](MouseFormat wanted) {
    if (on) mouse_format_ = wanted;
    else if (mouse_format_ == wanted) mouse_format_ = MouseFormat::Old;
  };
  switch (mode) {
    case 1: cursor_keys_ = on; break;
    case 5: reversed_ = on; break;
    case 6:
      origin_ = on;
      move_to(0, 0);
      break;
    case 7:
      wrap_ = on;
      if (!on) pending_wrap_ = false;
      break;
    case 9: mouse(MouseMode::Press); break;
    case 12: cursor_blinks_ = on; break;
    case 25: cursor_visible_ = on; break;
    case 41: tab_wraps_ = on; break;
    case 45: reverse_wrap_ = on; break;
    case 69:
      side_margins_ = on;
      left_ = 0;
      right_ = columns_ - 1;
      break;
    case 1045: reverse_wrap_further_ = on; break;
    case 1000: mouse(MouseMode::Click); break;
    case 1002: mouse(MouseMode::Drag); break;
    case 1003: mouse(MouseMode::Move); break;
    case 1004: focus_events_ = on; break;
    case 1005: format(MouseFormat::Utf8); break;
    case 1006: format(MouseFormat::Sgr); break;
    case 1007: wheel_as_keys_ = on; break;
    case 47: set_alternate(on, false); break;
    case 1047:
      if (!on && alternate_) erase_rows(0, rows_);
      set_alternate(on, false);
      break;
    case 1048:
      if (on) save_cursor();
      else restore_cursor();
      break;
    case 1049:
      if (on == alternate_) break;
      if (on) save_cursor();
      set_alternate(on, true);
      if (!on) restore_cursor();
      break;
    case 2004: bracketed_paste_ = on; break;
    case 80: sixel_still_ = on; break;
    case 2026: held_back_ = on; break;
    case 2027: joins_ = on; break;
    case 8452: sixel_beside_ = on; break;
    default: break;
  }
}

// 1 on, 2 off, 0 unknown
int Terminal::mode_state(int mode) const {
  const auto state = [](bool on) { return on ? 1 : 2; };
  switch (mode) {
    case 1: return state(cursor_keys_);
    case 5: return state(reversed_);
    case 6: return state(origin_);
    case 7: return state(wrap_);
    case 9: return state(mouse_ == MouseMode::Press);
    case 12: return state(cursor_blinks_);
    case 25: return state(cursor_visible_);
    case 47:
    case 1047:
    case 1049: return state(alternate_);
    case 41: return state(tab_wraps_);
    case 45: return state(reverse_wrap_);
    case 69: return state(side_margins_);
    case 1045: return state(reverse_wrap_further_);
    case 1000: return state(mouse_ == MouseMode::Click);
    case 1002: return state(mouse_ == MouseMode::Drag);
    case 1003: return state(mouse_ == MouseMode::Move);
    case 1004: return state(focus_events_);
    case 1005: return state(mouse_format_ == MouseFormat::Utf8);
    case 1006: return state(mouse_format_ == MouseFormat::Sgr);
    case 1007: return state(wheel_as_keys_);
    case 2004: return state(bracketed_paste_);
    case 80: return state(sixel_still_);
    case 2026: return state(held_back_);
    case 2027: return state(joins_);
    case 8452: return state(sixel_beside_);
    default: return 0;
  }
}

void Terminal::report_mode(int mode, bool own) {
  int state = own ? mode_state(mode) : 0;
  if (!own && mode == 4) state = insert_ ? 1 : 2;
  if (!own && mode == 20) state = new_line_ ? 1 : 2;
  // Others of the standard that no terminal has: they are always off.
  constexpr int kAlwaysOff[] = {1, 5, 7, 10, 11, 13, 14, 15, 16, 17, 18, 19};
  if (!own && std::ranges::find(kAlwaysOff, mode) != std::end(kAlwaysOff)) state = 4;
  reply_ += std::string("\x1b[") + (own ? "?" : "") + text_of(std::max(mode, 0)) + ";" + text_of(state) + "$y";
}

void Terminal::other_command(unsigned char byte) {
  if (marker_ && !(marker_ == '?' && middle_ == '$')) return;
  const int count = number(0, 1);
  const bool inside = between_sides() && y_ >= top_ && y_ <= bottom_;
  switch (middle_) {
    case ' ': {
      if (byte != 'q') return;
      const int style = std::max(numbers_[0], 0);
      cursor_ = style >= 5 ? CursorForm::Bar : style >= 3 ? CursorForm::Underline : CursorForm::Block;
      cursor_blinks_ = style % 2 == 1;  // 0 is what the user has: a still block
      return;
    }
    case '!':
      if (byte == 'p') soft_reset();
      return;
    case '"':
      if (byte == 'p') soft_reset();  // another kind of terminal: we stay what we are
      if (byte != 'q') return;
      protection_ = Protection::Dec;
      pen_.attributes = static_cast<std::uint16_t>(numbers_[0] == 1 ? pen_.attributes | kProtected
                                                                    : pen_.attributes & ~kProtected);
      return;
    case '\'':
      if (byte == '}' && inside) shift_columns(x_, top_, bottom_, count);
      if (byte == '~' && inside) shift_columns(x_, top_, bottom_, -count);
      return;
    case '*':
      if (byte == 'y') report_checksum();
      return;
    case '#':
      if (byte == '|') report_style();
      return;
    case '$':
      if (byte == 'p') report_mode(numbers_[0], marker_ == '?');
      else if (!marker_) rectangle_command(byte);
      return;
    default: return;
  }
}

std::optional<Terminal::Rectangle> Terminal::rectangle(std::size_t first) const {
  const int top = origin_ ? top_ : 0, left = origin_ ? left_ : 0;
  const int bottom = origin_ ? bottom_ : rows_ - 1, right = origin_ ? right_ : columns_ - 1;
  int from_y = top + number(first, 1) - 1, from_x = left + number(first + 1, 1) - 1;
  if (origin_) {
    from_y = std::min(from_y, bottom);
    from_x = std::min(from_x, right);
  }
  const Rectangle out{from_y, from_x,
                      std::min(top + number(first + 2, rows_) - 1, bottom),
                      std::min(left + number(first + 3, columns_) - 1, right)};
  if (out.top > out.bottom || out.left > out.right) return std::nullopt;
  return out;
}

// Copying (v), filling (x) and erasing ("z", and "{" for what isn't protected).
void Terminal::rectangle_command(unsigned char byte) {
  const std::optional<Rectangle> part = rectangle(byte == 'x' ? 1 : 0);
  if (!part) return;
  const int end = part->right + 1;
  if (byte == 'z' || byte == '{') {
    for (int y = part->top; y <= part->bottom; ++y)
      erase(y, part->left, end, byte == '{' && protection_ == Protection::Dec);
  } else if (byte == 'x') {
    const int code = numbers_[0] <= 0 ? ' ' : numbers_[0];
    if (code < 0x20 || (code > 0x7e && code < 0xa0) || code > 0xff) return;
    for (int y = part->top; y <= part->bottom; ++y) {
      Line &line = row(y);
      split_wide(line, part->left);
      split_wide(line, end);
      std::fill(line.cells.begin() + part->left, line.cells.begin() + end,
                Cell{.ch = static_cast<char32_t>(code), .fg = pen_.fg, .bg = pen_.bg, .attributes = pen_.attributes});
    }
  } else if (byte == 'v') {
    const int top = number(5, 1) - 1 + (origin_ ? top_ : 0), left = number(6, 1) - 1 + (origin_ ? left_ : 0);
    const int width = std::min(end - part->left, (origin_ ? right_ + 1 : columns_) - left);
    const int height = std::min(part->bottom - part->top + 1, (origin_ ? bottom_ + 1 : rows_) - top);
    if (width <= 0 || height <= 0) return;
    std::vector<std::vector<Cell>> copy;  // the two may overlap
    for (int y = 0; y < height; ++y) {
      const auto from = row(part->top + y).cells.begin() + part->left;
      copy.emplace_back(from, from + width);
      // Half a wide letter at an edge has nothing to be the half of.
      if (copy.back().front().attributes & kWideRest) copy.back().front() = blank();
      if (copy.back().back().attributes & kWide) copy.back().back() = blank();
    }
    for (int y = 0; y < height; ++y) {
      Line &line = row(top + y);
      split_wide(line, left);
      split_wide(line, left + width);
      std::ranges::copy(copy[static_cast<std::size_t>(y)], line.cells.begin() + left);
    }
  }
}

// What a terminal of the time would say about its printer, keyboard and so on.
void Terminal::report_state(int what) {
  const std::string start = "\x1b[?";
  switch (what) {
    case 6:
      reply_ += start + text_of(y_ + 1 - (origin_ ? top_ : 0)) + ";" + text_of(x_ + 1 - (origin_ ? left_ : 0)) +
                ";1R";  // the last is the page
      break;
    case 15: reply_ += start + "13n"; break;        // there is no printer
    case 25: reply_ += start + "21n"; break;        // the keys can't be changed
    case 26: reply_ += start + "27;1;0;0n"; break;  // a keyboard, and it is ready
    case 53:
    case 55: reply_ += start + "50n"; break;    // no locator
    case 56: reply_ += start + "57;0n"; break;  // nor a kind of it
    case 62: reply_ += "\x1b[0*{"; break;       // no room for macros
    case 63: reply_ += "\x1bP" + text_of(number(1, 0)) + "!~0000\x1b\\"; break;
    case 75: reply_ += start + "70n"; break;  // nothing went wrong
    case 85: reply_ += start + "83n"; break;  // one session only
    default: break;
  }
}

std::string Terminal::style_text(const Pen &pen) {
  std::string out = "0";
  const auto add = [&out](const std::string &what) { out += ";" + what; };
  constexpr std::pair<std::uint16_t, int> kNumbers[] = {{kBold, 1},    {kDim, 2},       {kItalic, 3}, {kBlink, 5},
                                                        {kInverse, 7}, {kInvisible, 8}, {kStrike, 9}, {kOverline, 53}};
  for (const auto &[bit, code] : kNumbers)
    if (pen.attributes & bit) add(text_of(code));
  const auto underline = (pen.attributes & kUnderlineBits) >> kUnderlineShift;
  if (underline == 1) add("4");
  else if (underline == 2) add("21");
  else if (underline > 1) add("4:" + text_of(underline));
  const auto colour = [&](Colour c, int first) {
    const auto low = static_cast<int>(c & 0xffU);
    if ((c & kColourKind) == kDirect)
      add(text_of(first + 8) + ":2::" + text_of(static_cast<int>(c >> 16 & 0xffU)) + ":" +
          text_of(static_cast<int>(c >> 8 & 0xffU)) + ":" + text_of(low));
    else if ((c & kColourKind) == kIndexed)
      add(low < 8 ? text_of(first + low) : low < 16 ? text_of(first + 60 + low - 8) : text_of(first + 8) + ":5:" + text_of(low));
  };
  colour(pen.fg, 30);
  colour(pen.bg, 40);
  return out;
}

// What all the places of a rectangle have in common.
void Terminal::report_style() {
  const std::optional<Rectangle> part = rectangle(0);
  if (!part) return;
  const Cell &first = row_to(part->top, 0).cells[static_cast<std::size_t>(part->left)];
  Pen common{.fg = first.fg, .bg = first.bg, .attributes = first.attributes};
  for (int y = part->top; y <= part->bottom; ++y)
    for (int x = part->left; x <= part->right; ++x) {
      const Cell &cell = row_to(y, 0).cells[static_cast<std::size_t>(x)];
      common.attributes &= cell.attributes;
      if (cell.fg != common.fg) common.fg = kDefaultColour;
      if (cell.bg != common.bg) common.bg = kDefaultColour;
    }
  reply_ += "\x1b[" + style_text(common) + "m";
}

// DECRQSS: a setting, as the sequence that would make it so.
void Terminal::report_setting(std::string_view which) {
  std::string value;
  if (which == "m") value = style_text(pen_);
  else if (which == "r") value = text_of(top_ + 1) + ";" + text_of(bottom_ + 1);
  else if (which == "s") value = text_of(left_ + 1) + ";" + text_of(right_ + 1);
  else if (which == " q") value = text_of(static_cast<int>(cursor_) * 2 + (cursor_blinks_ ? 1 : 2));
  else if (which == "\"q") value = pen_.attributes & kProtected ? "1" : "0";
  else if (which == "\"p") value = "64;1";
  else if (which == "t" || which == "*|") value = text_of(rows_);
  else if (which == "*x" || which == "$}" || which == "$~") value = "0";
  reply_ += value.empty() ? "\x1bP0$r\x1b\\" : "\x1bP1$r" + value + std::string(which) + "\x1b\\";
}

// Of a part of the screen: number; page; top; left; bottom; right.
void Terminal::report_checksum() {
  if (!may_read_) return;
  const int top = number(2, 1), left = number(3, 1);
  const int bottom = std::min(number(4, rows_), rows_), right = std::min(number(5, columns_), columns_);
  unsigned sum = 0;
  for (int y = top; y <= bottom; ++y)
    for (int x = left; x <= right; ++x) {
      const char32_t c = row_to(y - 1, 0).cells[static_cast<std::size_t>(x - 1)].ch;
      sum += is_cluster(c) ? clusters_[c - kClusters][0] : c && c < kTiles ? c : U' ';
    }
  std::array<char, 8> digits{};
  const int length = std::snprintf(digits.data(), digits.size(), "%04X", sum & 0xffffU);
  if (length > 0) reply_ += "\x1bP" + text_of(number(0, 0)) + "!~" + digits.data() + "\x1b\\";
}

void Terminal::window_command() {
  switch (numbers_[0]) {
    case 14: reply_ += "\x1b[4;" + text_of(rows_ * letter_height_) + ";" + text_of(columns_ * letter_width_) + "t"; break;
    case 16: reply_ += "\x1b[6;" + text_of(letter_height_) + ";" + text_of(letter_width_) + "t"; break;
    case 18: reply_ += "\x1b[8;" + text_of(rows_) + ";" + text_of(columns_) + "t"; break;
    case 22:
      if (titles_.size() < kMostTitles) titles_.push_back(title_);
      break;
    case 23:
      if (titles_.empty()) break;
      title_ = std::move(titles_.back());
      titles_.pop_back();
      break;
    default: break;  // moving and resizing are the user's; the title is told to nobody
  }
}

void Terminal::end_string() {
  state_ = State::Ground;
  if (string_kind_ == 'P' && string_.starts_with("$q")) return report_setting(std::string_view(string_).substr(2));
  if (string_kind_ == 'P' || string_kind_ == '_') {
    const std::string all = std::exchange(string_, {});  // it may be long: not kept
    if (!habits_.images) return;
    if (string_kind_ == '_') {
      if (all.starts_with('G')) graphics(std::string_view(all).substr(1));
      return;
    }
    const std::size_t kind = all.find_first_not_of("0123456789;");
    if (kind != std::string::npos && all[kind] == 'q') show_sixel(std::string_view(all).substr(kind + 1));
    return;
  }
  if (string_kind_ != ']') return;
  const std::string_view all = string_;
  int command = -1;
  const auto [end, error] = std::from_chars(all.data(), all.data() + all.size(), command);
  if (error != std::errc()) return;
  std::string_view text = all.substr(static_cast<std::size_t>(end - all.data()));
  if (text.starts_with(';')) text.remove_prefix(1);
  switch (command) {
    case 0:
    case 2:
      title_.clear();
      for (const char c : text.substr(0, kLongestTitle))
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) title_ += c;
      break;
    case 7: folder_ = folder_of(text); break;
    case 8: link_command(text); break;
    case 52: copy_command(text); break;
    case 133:  // of all these marks only the beginning of a prompt matters here
      if (text.starts_with('A') && !alternate_) prompt_ = screen_line() + y_;
      break;
    default: colour_command(command, text);
  }
}

// "parameters;address"; without an address the link ends.
void Terminal::link_command(std::string_view text) {
  pen_.link = 0;
  const std::size_t semicolon = text.find(';');
  if (!habits_.links || semicolon == std::string_view::npos) return;
  const std::string address(text.substr(semicolon + 1));
  // Only what is opened without a danger, and nothing that hides.
  constexpr std::array<std::string_view, 5> kKinds{"https://", "http://", "ftp://", "file://", "mailto:"};
  if (address.size() > kLongestAddress ||
      std::ranges::none_of(kKinds, [&](std::string_view kind) { return address.starts_with(kind); }) ||
      std::ranges::any_of(address, [](char c) { return static_cast<unsigned char>(c) <= 0x20 || c == 0x7f; }))
    return;
  const auto known = link_numbers_.find(address);
  if (known != link_numbers_.end()) {
    pen_.link = known->second;
    return;
  }
  if (links_.size() >= kMostLinks) return;
  links_.push_back(address);
  pen_.link = static_cast<std::uint16_t>(links_.size());
  link_numbers_.emplace(address, pen_.link);
}

// "c;text in base64", for the clipboard. A question for what is there gets no answer.
void Terminal::copy_command(std::string_view text) {
  const std::size_t semicolon = text.find(';');
  if (!habits_.clipboard || semicolon == std::string_view::npos || text.substr(semicolon + 1) == "?") return;
  std::string plain = from_base64(text.substr(semicolon + 1));
  std::erase(plain, '\0');
  const std::string_view where = text.substr(0, semicolon);
  if (!plain.empty()) copied_ = Copied{.text = std::move(plain), .primary = where.starts_with('p')};
}

// XTSMGRAPHICS: how many colours (1) and how many pixels (2) Sixel pictures may have.
void Terminal::report_graphics() {
  const int what = numbers_[0];
  std::string value;
  if (habits_.images && what == 1) value = "1024";
  if (habits_.images && what == 2)
    value = text_of(columns_ * letter_width_) + ";" + text_of(rows_ * letter_height_);
  reply_ += "\x1b[?" + text_of(std::max(what, 0)) + (value.empty() ? ";1" : ";0;" + value) + "S";
}

// 4: the 256 colours; 10, 11, 12: text, ground, cursor; 100 more: back to the user's.
void Terminal::colour_command(int command, std::string_view text) {
  const auto answer = [&](const std::string &what, std::uint32_t rgb) {
    reply_ += "\x1b]" + what + ";" + colour_text(rgb) + "\x1b\\";
  };
  const auto next = [&text] {
    const std::string_view part = text.substr(0, text.find(';'));
    text.remove_prefix(std::min(part.size() + 1, text.size()));
    return part;
  };
  std::uint32_t Palette::*const special[] = {&Palette::text, &Palette::ground, &Palette::cursor};
  if (command == 4 || command == 104) {
    if (command == 104 && text.empty()) palette_.colours = user_palette_.colours;
    while (!text.empty()) {
      const std::string_view which = next();
      std::size_t i = 0;
      const auto [end, error] = std::from_chars(which.data(), which.data() + which.size(), i);
      if (error != std::errc() || end != which.data() + which.size() || i >= palette_.colours.size()) return;
      if (command == 104) {
        palette_.colours[i] = user_palette_.colours[i];
        continue;
      }
      const std::string_view value = next();
      if (value == "?") answer("4;" + std::to_string(i), palette_.colours[i]);
      else if (const auto rgb = parse_colour(value)) palette_.colours[i] = *rgb;
    }
  } else if (command >= 10 && command <= 12) {
    // More of them mean the ones that follow.
    for (; command <= 12 && !text.empty(); ++command) {
      const std::string_view value = next();
      std::uint32_t &colour = palette_.*special[command - 10];
      if (value == "?") answer(text_of(command), colour);
      else if (const auto rgb = parse_colour(value)) colour = *rgb;
    }
  } else if (command >= 110 && command <= 112) {
    palette_.*special[command - 110] = user_palette_.*special[command - 110];
  } else {
    return;
  }
  ++palette_changes_;
}

}  // namespace nexo::vt
