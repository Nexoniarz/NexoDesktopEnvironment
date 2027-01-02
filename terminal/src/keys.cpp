// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "keys.hpp"

#include <array>

namespace nexo {

namespace {

// Keysyms, from X11/keysymdef.h.
constexpr int kBackspace = 0xff08, kTab = 0xff09, kReturn = 0xff0d, kEscape = 0xff1b, kHome = 0xff50,
              kLeft = 0xff51, kUp = 0xff52, kRight = 0xff53, kDown = 0xff54, kPageUp = 0xff55,
              kPageDown = 0xff56, kEnd = 0xff57, kInsert = 0xff63, kDelete = 0xffff, kKeypadEnter = 0xff8d,
              kF1 = 0xffbe, kF12 = 0xffc9;

int modifier(Held held) { return 1 + (held.shift ? 1 : 0) + (held.alt ? 2 : 0) + (held.control ? 4 : 0); }

// "ESC [ H", or with a modifier "ESC [ 1 ; 5 H".
std::string letter_key(char letter, int modifiers, bool application) {
  if (modifiers > 1) return "\x1b[1;" + std::to_string(modifiers) + letter;
  return std::string(application ? "\x1bO" : "\x1b[") + letter;
}

std::string number_key(int number, int modifiers) {
  return "\x1b[" + std::to_string(number) + (modifiers > 1 ? ";" + std::to_string(modifiers) : "") + "~";
}

std::string erase_key(EraseKey what, int modifiers) {
  if (what == EraseKey::Sequence) return number_key(3, modifiers);
  return what == EraseKey::Delete ? "\x7f" : "\b";
}

std::string function_key(int number, int modifiers) {
  constexpr std::array<int, 8> kNumbers{15, 17, 18, 19, 20, 21, 23, 24};  // F5 to F12
  if (number <= 4) return letter_key(static_cast<char>('P' + number - 1), modifiers, true);
  return number_key(kNumbers[static_cast<std::size_t>(number - 5)], modifiers);
}

}  // namespace

std::string key_bytes(int key, std::string_view text, Held held, const vt::Terminal &terminal, EraseKeys erase) {
  const int modifiers = modifier(held);
  const bool application = terminal.cursor_keys();
  const std::string prefix = held.alt ? "\x1b" : "";
  if (key >= kF1 && key <= kF12) return function_key(key - kF1 + 1, modifiers);
  switch (key) {
    case kUp: return letter_key('A', modifiers, application);
    case kDown: return letter_key('B', modifiers, application);
    case kRight: return letter_key('C', modifiers, application);
    case kLeft: return letter_key('D', modifiers, application);
    case kHome: return letter_key('H', modifiers, application);
    case kEnd: return letter_key('F', modifiers, application);
    case kInsert: return number_key(2, modifiers);
    case kDelete: return erase_key(erase.delete_key, modifiers);
    case kPageUp: return number_key(5, modifiers);
    case kPageDown: return number_key(6, modifiers);
    case kBackspace: {
      if (erase.backspace == EraseKey::Sequence) return erase_key(erase.backspace, modifiers);
      // Ctrl makes it the other one of the two.
      const bool control_h = (erase.backspace == EraseKey::ControlH) != held.control;
      return prefix + (control_h ? "\b" : "\x7f");
    }
    case kTab: return held.shift ? "\x1b[Z" : prefix + "\t";
    case kReturn:
    case kKeypadEnter: return prefix + "\r";
    case kEscape: return prefix + "\x1b";
    default: break;
  }
  if (held.control && text.size() <= 1) {
    // These come without a text, or with the digit's.
    constexpr std::string_view kKeys = " 2345678/";
    constexpr std::string_view kCodes{"\0\0\x1b\x1c\x1d\x1e\x1f\x7f\x1f", 9};
    const std::size_t i = key > 0 && key < 0x80 ? kKeys.find(static_cast<char>(key)) : std::string_view::npos;
    if (i != std::string_view::npos) return prefix + kCodes[i];
  }
  if (text.empty()) return {};
  return prefix + std::string(text);
}

std::string mouse_bytes(MouseEvent event, int button, int column, int row, Held held,
                        const vt::Terminal &terminal) {
  using vt::MouseFormat;
  using vt::MouseMode;
  const MouseMode mode = terminal.mouse();
  if (mode == MouseMode::Off || column < 0 || row < 0) return {};
  if (mode == MouseMode::Press && event != MouseEvent::Press) return {};
  if (event == MouseEvent::Move &&
      (mode == MouseMode::Click || (mode == MouseMode::Drag && button == kNoButton)))
    return {};
  int code = button;
  if (event == MouseEvent::Move) code += 32;
  if (mode != MouseMode::Press) code += (held.shift ? 4 : 0) + (held.alt ? 8 : 0) + (held.control ? 16 : 0);
  if (terminal.mouse_format() == MouseFormat::Sgr)
    return "\x1b[<" + std::to_string(code) + ";" + std::to_string(column + 1) + ";" + std::to_string(row + 1) +
           (event == MouseEvent::Release ? "m" : "M");
  if (event == MouseEvent::Release) code = (code & ~3) | kNoButton;
  std::string out = "\x1b[M";
  const int most = terminal.mouse_format() == MouseFormat::Utf8 ? 0x7ff : 0xff;
  for (const int value : {code + 32, column + 33, row + 33}) {
    if (value > most) return {};
    if (terminal.mouse_format() == MouseFormat::Utf8) vt::append_utf8(out, static_cast<char32_t>(value));
    else out += static_cast<char>(static_cast<unsigned char>(value));
  }
  return out;
}

std::string paste_bytes(std::string_view text, bool bracketed) {
  std::string out = bracketed ? "\x1b[200~" : "";
  for (std::size_t i = 0; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
    if (c == '\n' || c == '\r') out += '\r';
    else if (c == '\t' || (c >= 0x20 && c != 0x7f)) out += static_cast<char>(c);
  }
  if (bracketed) out += "\x1b[201~";
  return out;
}

}  // namespace nexo
