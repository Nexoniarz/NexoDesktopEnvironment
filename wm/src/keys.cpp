// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "keys.hpp"

#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <stdexcept>

namespace nexowm {

namespace {
constexpr std::uint16_t kModifierBits = 0xFF;  // Shift, Lock, Control, Mod1-Mod5
constexpr int kModifierCount = 8;
}  // namespace

std::optional<KeyCombo> parse_key_combo(std::string_view text) {
  KeyCombo combo;
  while (true) {
    const auto plus = text.find('+');
    const std::string part(text.substr(0, plus));
    if (plus == std::string_view::npos) {
      const xkb_keysym_t sym = xkb_keysym_from_name(part.c_str(), XKB_KEYSYM_CASE_INSENSITIVE);
      if (sym == XKB_KEY_NoSymbol) return std::nullopt;
      combo.keysym = sym;
      return combo;
    }
    if (part == "Shift") combo.shift = true;
    else if (part == "Ctrl" || part == "Control") combo.control = true;
    else if (part == "Alt") combo.alt = true;
    else if (part == "Super") combo.super = true;
    else return std::nullopt;
    text.remove_prefix(plus + 1);
  }
}

Keys::Keys(X11 &x) : x_(x), symbols_(xcb_key_symbols_alloc(x)) {
  if (!symbols_) throw std::runtime_error("cannot read the keyboard mapping");
  find_modifiers();
}

void Keys::find_modifiers() {
  alt_ = XCB_MOD_MASK_1;
  super_ = XCB_MOD_MASK_4;
  num_lock_ = 0;
  const Reply<xcb_get_modifier_mapping_reply_t> map(
      xcb_get_modifier_mapping_reply(x_, xcb_get_modifier_mapping(x_), nullptr));
  if (!map) return;
  const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(map.get());
  const int per_modifier = map->keycodes_per_modifier;
  for (int mod = 0; mod < kModifierCount; ++mod) {
    for (int i = 0; i < per_modifier; ++i) {
      const xcb_keycode_t code = codes[mod * per_modifier + i];
      if (code == 0) continue;
      const auto mask = static_cast<std::uint16_t>(1U << mod);
      switch (keysym(code)) {
        case XKB_KEY_Alt_L: alt_ = mask; break;
        case XKB_KEY_Super_L: super_ = mask; break;
        case XKB_KEY_Num_Lock: num_lock_ = mask; break;
        default: break;
      }
    }
  }
}

std::vector<std::uint16_t> Keys::lock_variants() const {
  std::vector<std::uint16_t> variants{0, XCB_MOD_MASK_LOCK};
  if (num_lock_ != 0) {
    variants.push_back(num_lock_);
    variants.push_back(static_cast<std::uint16_t>(num_lock_ | XCB_MOD_MASK_LOCK));
  }
  return variants;
}

std::vector<std::string> Keys::bind(const std::map<std::string, std::string> &keys) {
  std::vector<std::string> warnings;
  std::map<std::pair<xcb_keycode_t, std::uint16_t>, Binding> wanted;
  for (const auto &[text, action] : keys) {
    if (action == "none" || text == kSuperAlone) continue;  // that one is no grab
    const auto combo = parse_key_combo(text);
    if (!combo) {
      warnings.push_back("unknown key combination \"" + text + "\"");
      continue;
    }
    std::uint16_t mods = 0;
    if (combo->shift) mods |= XCB_MOD_MASK_SHIFT;
    if (combo->control) mods |= XCB_MOD_MASK_CONTROL;
    if (combo->alt) mods |= alt_;
    if (combo->super) mods |= super_;

    const Reply<xcb_keycode_t> codes(xcb_key_symbols_get_keycode(symbols_.get(), combo->keysym));
    if (!codes) {
      warnings.push_back("no key on this keyboard for \"" + text + "\"");
      continue;
    }
    for (const xcb_keycode_t *code = codes.get(); *code != XCB_NO_SYMBOL; ++code)
      wanted[{*code, mods}] = Binding{mods, action, text};
  }

  // Servers announce a new mapping each time another keyboard is used, mostly
  // with nothing changed. Grabbing again would lose keys pressed meanwhile.
  const std::vector<std::uint16_t> locks = lock_variants();
  if (wanted == bindings_ && locks == grabbed_locks_) return warnings;

  bindings_ = std::move(wanted);
  grabbed_locks_ = locks;
  xcb_ungrab_key(x_, XCB_GRAB_ANY, x_.root(), XCB_MOD_MASK_ANY);
  for (const auto &[key, binding] : bindings_) {
    std::vector<xcb_void_cookie_t> cookies;
    for (const std::uint16_t lock : locks)
      cookies.push_back(xcb_grab_key_checked(
          x_, 1, x_.root(), static_cast<std::uint16_t>(binding.modifiers | lock), key.first,
          XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC));
    bool refused = false;
    for (const auto cookie : cookies)
      if (const Reply<xcb_generic_error_t> error(xcb_request_check(x_, cookie)); error)
        refused = true;
    if (refused) warnings.push_back("another program already uses \"" + binding.keys + "\"");
  }
  return warnings;
}

void Keys::refresh(xcb_mapping_notify_event_t *event) {
  xcb_refresh_keyboard_mapping(symbols_.get(), event);
  find_modifiers();
}

const Binding *Keys::find(xcb_keycode_t code, std::uint16_t state) const {
  const auto it = bindings_.find({code, clean(state)});
  return it == bindings_.end() ? nullptr : &it->second;
}

bool Keys::has_action(xcb_keycode_t code, std::string_view start) const {
  return std::ranges::any_of(bindings_, [&](const auto &b) { return b.first.first == code && b.second.action.starts_with(start); });
}

xcb_keysym_t Keys::keysym(xcb_keycode_t code) const {
  return xcb_key_symbols_get_keysym(symbols_.get(), code, 0);
}

std::uint16_t Keys::clean(std::uint16_t state) const {
  return static_cast<std::uint16_t>(state & kModifierBits & ~(num_lock_ | XCB_MOD_MASK_LOCK));
}

}  // namespace nexowm
