// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What a controller does in the desktop: the key Home, the mouse, and the keys
// for the overlay and the keyboard on the screen. Without a display in here.
#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "pad_settings.hpp"

namespace nde {

class PadControl {
 public:
  using Clock = std::chrono::steady_clock;
  static constexpr auto kHoldHome = std::chrono::milliseconds(2500), kTwice = std::chrono::milliseconds(450);

  struct Output {
    std::function<void(int x, int y)> move;
    std::function<void(int button, bool down)> button;
    std::function<void(const std::string &keys, bool down)> keys;
    std::function<void(const std::string &command)> run;
    std::function<void()> toggle_keyboard, toggle_overlay;
    std::function<void(const std::string &pad, bool on)> mouse_changed;  // the desktop has it now, or a game again
    std::function<void(PadKey key)> type;  // for the keyboard on the screen
  };
  PadControl(const PadSettings &settings, Output output) : settings_(settings), out_(std::move(output)) {}

  void came(const std::string &pad);
  void gone(const std::string &pad);
  void hear(const std::string &pad, const PadEvent &event, Clock::time_point now);
  void tick(Clock::time_point now);  // while busy(), many times a second
  bool busy() const;                 // something is held or moves

  void show_overlay(bool on);   // it has come, or gone
  void show_keyboard(bool on);
  bool is_mouse(const std::string &pad) const;
  void set_mouse(const std::string &pad, bool on);
  void toggle_mouse();          // of all of them

 private:
  struct Pad {
    bool mouse = false, slow = false;
    std::optional<Clock::time_point> home_since, home_tapped;
    std::array<double, 4> sticks{};
    std::optional<PadKey> tilted;  // as the cross
    std::map<PadKey, std::string> held;  // what each key has begun, to end the same
    double x = 0, y = 0, wheel_x = 0, wheel_y = 0;  // less than a whole pixel or step
    std::optional<std::pair<PadKey, Clock::time_point>> repeated;
  };
  void press(const std::string &id, Pad &pad, PadKey key, Clock::time_point now);
  void release(Pad &pad, PadKey key);
  void tap(const std::string &keys);
  void tilt(const std::string &id, Pad &pad, Clock::time_point now);
  void begin(const std::string &action, Pad &pad);
  void end(const std::string &action, Pad &pad);
  void let_go(Pad &pad);  // everything
  void home(const std::string &id, Pad &pad, bool down, Clock::time_point now);
  void steer(const std::string &id, Pad &pad, double seconds);
  double part(const PadProfile &profile, double value) const;
  bool steers(const Pad &pad) const;  // moves the pointer now

  const PadSettings &settings_;
  const Output out_;
  std::map<std::string, Pad> pads_;
  std::optional<Clock::time_point> last_;
  bool overlay_ = false, keyboard_ = false;
};

}  // namespace nde
