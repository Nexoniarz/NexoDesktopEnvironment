// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "screen_keyboard.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "i18n.hpp"
#include "look.hpp"

namespace nde {

namespace {

constexpr int kRows = 5, kGap = 5, kEdge = 10, kRowHeight = 48;
constexpr double kUnits = 15;  // how many usual keys a row is long
constexpr int kWidest = 1000, kAbove = 64;  // the taskbar
constexpr double kLook = 0.5;

// The codes of keys by where they are, which X servers with XKB all have from PC keyboards.
constexpr std::uint8_t kDigits = 10, kFirstRow = 24, kSecondRow = 38, kThirdRow = 52, kGrave = 49, kBackslash = 51;

std::uint8_t code_of(KeySym symbol) { return XKeysymToKeycode(n_display, symbol); }

int current_layout() {
  XkbStateRec state{};
  return XkbGetState(n_display, XkbUseCoreKbd, &state) == 0 ? state.group : 0;
}

}  // namespace

ScreenKeyboard::ScreenKeyboard(FakeInput &input, std::function<void(bool)> shown_changed)
    : N_Shell_Window(kWidest, kRows * (kRowHeight + kGap) - kGap + 2 * kEdge), input_(input), shown_changed_(std::move(shown_changed)) {
  copy_label(_("On-screen keyboard"));
  xclass("nexo-keyboard");
  end();
  layer(OVERLAY);
  edges(EDGE_BOTTOM);
  gap(0, 0, 0, kAbove);
  keyboard(KEYBOARD_NEVER);
  callback([](N_Widget *w, void *) { static_cast<ScreenKeyboard *>(w)->hide(); });
}

ScreenKeyboard::~ScreenKeyboard() { Ntk::remove_timeout(on_look, this); }

void ScreenKeyboard::make_keys() {
  using enum Key::Does;
  shift_ = code_of(XK_Shift_L);
  alt_gr_ = code_of(XK_ISO_Level3_Shift);
  keys_.clear();
  double x = 0;
  int row = 0;
  const auto add = [&](std::uint8_t code, double width, std::string name = {}, Key::Does does = Type) {
    if (code != 0 || does == Close) keys_.push_back({.code = code, .does = does, .name = std::move(name), .x = x, .width = width, .row = row});
    x += width;
  };
  const auto letters = [&](std::uint8_t first, int count) {
    for (int i = 0; i < count; ++i) add(static_cast<std::uint8_t>(first + i), 1);
  };
  const auto next = [&] {
    x = 0;
    ++row;
  };
  add(kGrave, 1);
  letters(kDigits, 12);
  add(code_of(XK_BackSpace), 2, "⌫");
  next();
  add(code_of(XK_Tab), 1.5, "⇥");
  letters(kFirstRow, 12);
  add(kBackslash, 1.5);
  next();
  add(code_of(XK_Escape), 1.75, "Esc");
  letters(kSecondRow, 11);
  add(code_of(XK_Return), 2.25, "⏎");
  next();
  add(shift_, 2.25, "⇧", Hold);
  letters(kThirdRow, 10);
  add(code_of(XK_Up), 1, "↑");
  add(shift_, 1.75, "⇧", Hold);
  next();
  add(code_of(XK_Control_L), 1.25, "Ctrl", Hold);
  add(code_of(XK_Alt_L), 1.25, "Alt", Hold);
  add(code_of(XK_space), 6.25, " ");
  add(alt_gr_, 1.25, "AltGr", Hold);
  add(code_of(XK_Left), 1, "←");
  add(code_of(XK_Down), 1, "↓");
  add(code_of(XK_Right), 1, "→");
  // TRANSLATORS: a key of the keyboard on the screen, which closes it
  add(0, kUnits - x, _("Close"), Close);
}

bool ScreenKeyboard::holds(std::uint8_t code) const {
  return code != 0 && std::ranges::any_of(keys_, [code](const Key &key) { return key.held && key.code == code; });
}

std::string ScreenKeyboard::letter(std::uint8_t code) const {
  const int level = (holds(shift_) ? 1 : 0) + (holds(alt_gr_) ? 2 : 0);
  KeySym symbol = XkbKeycodeToKeysym(n_display, code, layout_, level);
  if (symbol == NoSymbol) symbol = XkbKeycodeToKeysym(n_display, code, 0, level);
  // Those that go onto the next letter: the signs themselves, as far as there are any.
  constexpr std::array<std::pair<KeySym, const char *>, 10> kDead{
      {{XK_dead_grave, "`"}, {XK_dead_acute, "´"}, {XK_dead_circumflex, "^"}, {XK_dead_tilde, "~"}, {XK_dead_diaeresis, "¨"},
       {XK_dead_caron, "ˇ"}, {XK_dead_cedilla, "¸"}, {XK_dead_abovering, "˚"}, {XK_dead_ogonek, "˛"}, {XK_dead_abovedot, "˙"}}};
  for (const auto &[dead, sign] : kDead)
    if (symbol == dead) return sign;
  constexpr std::size_t kLongest = 8;
  std::array<char, kLongest> text{};
  return xkb_keysym_to_utf8(static_cast<xkb_keysym_t>(symbol), text.data(), text.size()) > 1 ? text.data() : "";
}

void ScreenKeyboard::fill() {
  clear();
  begin();
  color(N_Relief::color(RELIEF_PLANE));
  const double unit = (w() - 2 * kEdge + kGap) / kUnits;
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    Key &key = keys_[i];
    const int from = kEdge + static_cast<int>(std::lround(key.x * unit)), to = kEdge + static_cast<int>(std::lround((key.x + key.width) * unit));
    key.button = new N_Button(from, kEdge + key.row * (kRowHeight + kGap), to - from - kGap, kRowHeight);
    key.button->clear_visible_focus();
    key.button->on([this, i] {
      by_pad_ = false;
      type(i);
    });
  }
  end();
  name_keys();
}

void ScreenKeyboard::name_keys() {
  constexpr int kLetter = 18, kWord = 14;
  for (Key &key : keys_) {
    const std::string name = key.name.empty() ? letter(key.code) : key.name;
    // "@" is the beginning of a sign for the toolkit.
    key.button->copy_label(name == "@" ? "@@" : name.c_str());
    key.button->labelsize(key.name.size() >= 3 && static_cast<unsigned char>(key.name[0]) < 0x80 ? kWord : kLetter);
  }
  mark();
}

void ScreenKeyboard::mark() {
  for (std::size_t i = 0; i < keys_.size(); ++i)
    N_Relief::style(keys_[i].button, keys_[i].held || (by_pad_ && i == chosen_) ? RELIEF_STYLE_PRIMARY : RELIEF_STYLE_KEY);
  redraw();
}

void ScreenKeyboard::show() {
  if (shown()) return;
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_xywh(x, y, width, height, screen() < 0 ? 0 : screen());
  size(std::min(width - 2 * kGap, kWidest), h());
  layout_ = current_layout();
  make_keys();
  chosen_ = 0;
  for (std::size_t i = 0; i < keys_.size(); ++i)
    if (keys_[i].code == kSecondRow + 4) chosen_ = i;  // in the middle
  fill();
  N_Shell_Window::show();
  constexpr int kRound = 12;
  round_window(*this, std::min(kRound, static_cast<int>(corner_of(kRowHeight))), Height::Window);
  Ntk::add_timeout(kLook, on_look, this);
  shown_changed_(true);
}

void ScreenKeyboard::hide() {
  if (!shown()) return;
  Ntk::remove_timeout(on_look, this);
  N_Shell_Window::hide();
  shown_changed_(false);
}

void ScreenKeyboard::toggle() { shown() ? hide() : show(); }

void ScreenKeyboard::on_look(void *data) {
  auto *self = static_cast<ScreenKeyboard *>(data);
  Ntk::repeat_timeout(kLook, on_look, data);
  if (const int now = current_layout(); now != self->layout_) {
    self->layout_ = now;
    self->name_keys();
  }
}

void ScreenKeyboard::type(std::size_t number) {
  if (number >= keys_.size()) return;
  Key &key = keys_[number];
  if (key.does == Key::Does::Close) return hide();
  if (key.does == Key::Does::Hold) {
    const bool on = !key.held;
    for (Key &other : keys_)
      if (other.code == key.code) other.held = on;  // there are two for capitals
    return name_keys();
  }
  std::vector<std::uint8_t> held;
  for (const Key &other : keys_)
    if (other.held && std::ranges::find(held, other.code) == held.end()) held.push_back(other.code);
  for (const std::uint8_t code : held) input_.code(code, true);
  input_.code(key.code, true);
  input_.code(key.code, false);
  for (const std::uint8_t code : held) input_.code(code, false);
  if (held.empty()) return mark();
  for (Key &other : keys_) other.held = false;
  name_keys();
}

// To the one whose middle is the nearest in that direction; around at the ends.
void ScreenKeyboard::go(int across, int along) {
  by_pad_ = true;
  const Key &now = keys_[chosen_];
  const auto middle = [](const Key &key) { return key.x + key.width / 2; };
  const int row = (now.row + along + kRows) % kRows;
  std::vector<std::size_t> beside;
  for (std::size_t i = 0; i < keys_.size(); ++i)
    if (keys_[i].row == row) beside.push_back(i);
  if (beside.empty()) return;
  if (along != 0) {
    chosen_ = *std::ranges::min_element(beside, {}, [&](std::size_t i) { return std::abs(middle(keys_[i]) - middle(now)); });
  } else {
    const auto at = std::ranges::find(beside, chosen_) - beside.begin(), count = static_cast<std::ptrdiff_t>(beside.size());
    chosen_ = beside[static_cast<std::size_t>((at + across + count) % count)];
  }
  mark();
}

void ScreenKeyboard::press(PadKey key) {
  if (!shown()) return;
  const auto type_code = [this](KeySym symbol) {
    const std::uint8_t code = code_of(symbol);
    const auto it = std::ranges::find(keys_, code, &Key::code);
    if (code != 0 && it != keys_.end()) type(static_cast<std::size_t>(it - keys_.begin()));
  };
  switch (key) {
    case PadKey::Up: return go(0, -1);
    case PadKey::Down: return go(0, 1);
    case PadKey::Left: return go(-1, 0);
    case PadKey::Right: return go(1, 0);
    case PadKey::South:
      by_pad_ = true;
      return type(chosen_);
    case PadKey::East: return hide();
    case PadKey::West: return type_code(XK_BackSpace);
    case PadKey::North: return type_code(XK_space);
    case PadKey::Start: return type_code(XK_Return);
    case PadKey::LeftShoulder: return type_code(XK_Shift_L);
    case PadKey::RightShoulder: return type_code(XK_ISO_Level3_Shift);
    default: return;
  }
}

}  // namespace nde
