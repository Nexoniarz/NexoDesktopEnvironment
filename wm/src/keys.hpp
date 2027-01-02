// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Key combinations: parsing "Super+Shift+Left" and grabbing them on the root
// window, whatever the state of Caps Lock and Num Lock.
#pragma once

#include <xcb/xcb_keysyms.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "x11.hpp"

namespace nexowm {

// The Super key pressed and released with nothing in between.
inline constexpr const char *kSuperAlone = "Super";

struct KeyCombo {
  bool shift = false, control = false, alt = false, super = false;
  xcb_keysym_t keysym = XCB_NO_SYMBOL;
};

std::optional<KeyCombo> parse_key_combo(std::string_view text);

struct Binding {
  std::uint16_t modifiers = 0;
  std::string action;
  std::string keys;  // as written in the settings
  bool operator==(const Binding &) const = default;
};

class Keys {
 public:
  explicit Keys(X11 &x);

  // Replaces all grabs, if anything changes. Returns a warning for each combination that is wrong
  // or taken by another program.
  std::vector<std::string> bind(const std::map<std::string, std::string> &keys);
  void refresh(xcb_mapping_notify_event_t *event);  // the keyboard layout changed

  const Binding *find(xcb_keycode_t code, std::uint16_t state) const;
  // Whether the key does something that begins like that, together with any others.
  bool has_action(xcb_keycode_t code, std::string_view start) const;
  xcb_keysym_t keysym(xcb_keycode_t code) const;

  // `state` without the locks, mouse buttons and layout group.
  std::uint16_t clean(std::uint16_t state) const;
  std::uint16_t super_mask() const { return super_; }
  // The lock combinations a passive grab has to be repeated for.
  std::vector<std::uint16_t> lock_variants() const;

 private:
  struct SymbolsDeleter {
    void operator()(xcb_key_symbols_t *s) const noexcept { xcb_key_symbols_free(s); }
  };

  void find_modifiers();

  X11 &x_;
  std::unique_ptr<xcb_key_symbols_t, SymbolsDeleter> symbols_;
  std::uint16_t alt_ = XCB_MOD_MASK_1;
  std::uint16_t super_ = XCB_MOD_MASK_4;
  std::uint16_t num_lock_ = XCB_MOD_MASK_2;
  std::map<std::pair<xcb_keycode_t, std::uint16_t>, Binding> bindings_;
  std::vector<std::uint16_t> grabbed_locks_;
};

}  // namespace nexowm
