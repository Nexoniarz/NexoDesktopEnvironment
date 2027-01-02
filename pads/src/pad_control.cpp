// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pad_control.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace nde {

namespace {

constexpr int kWheelUp = 4, kWheelDown = 5, kWheelLeft = 6, kWheelRight = 7;
constexpr double kPixels = 1100, kSteps = 14;  // in a second, with the stick all the way
constexpr double kSlow = 0.3;
constexpr auto kFirstRepeat = std::chrono::milliseconds(420), kNextRepeat = std::chrono::milliseconds(90);

int button_of(const std::string &action) {
  constexpr int kBack = 8, kForward = 9;
  if (action == "click") return 1;
  if (action == "middle-click") return 2;
  if (action == "right-click") return 3;
  if (action == "page-back") return kBack;
  if (action == "page-forward") return kForward;
  return 0;
}

std::string keys_of(const std::string &action) {
  if (action.starts_with(kPadKeysAction)) return action.substr(kPadKeysAction.size());
  const auto &all = pad_actions();
  const auto it = std::ranges::find(all, action, &PadAction::id);
  return it == all.end() ? std::string() : std::string(it->keys);
}

bool is_cross(PadKey key) { return key == PadKey::Up || key == PadKey::Down || key == PadKey::Left || key == PadKey::Right; }

// What the overlay hears: as from a keyboard, so that it can be used with one as well.
std::string overlay_keys(PadKey key) {
  switch (key) {
    case PadKey::Up: return "Up";
    case PadKey::Down: return "Down";
    case PadKey::Left: return "Left";
    case PadKey::Right: return "Right";
    case PadKey::South: return "space";
    case PadKey::East: return "Escape";
    case PadKey::LeftShoulder: return "Prior";
    case PadKey::RightShoulder: return "Next";
    case PadKey::LeftTrigger: return "Ctrl+Prior";  // what is at the left: the kinds of pages
    case PadKey::RightTrigger: return "Ctrl+Next";
    case PadKey::West: return "Tab";
    default: return {};
  }
}

}  // namespace

void PadControl::came(const std::string &pad) {
  if (pads_.contains(pad)) return;
  pads_[pad];
  const auto choice = settings_.pads.find(pad);
  if (choice != settings_.pads.end() && choice->second.mouse_at_once) set_mouse(pad, true);
}

void PadControl::gone(const std::string &pad) {
  const auto it = pads_.find(pad);
  if (it == pads_.end()) return;
  let_go(it->second);
  pads_.erase(it);
}

bool PadControl::is_mouse(const std::string &pad) const {
  const auto it = pads_.find(pad);
  return it != pads_.end() && it->second.mouse;
}

void PadControl::set_mouse(const std::string &pad, bool on) {
  const auto it = pads_.find(pad);
  if (it == pads_.end() || it->second.mouse == on) return;
  let_go(it->second);
  it->second.mouse = on;
  out_.mouse_changed(pad, on);
}

void PadControl::toggle_mouse() {
  const bool any = std::ranges::any_of(pads_, [](const auto &one) { return one.second.mouse; });
  for (const auto &[id, pad] : pads_) set_mouse(id, !any);
}

void PadControl::show_overlay(bool on) {
  overlay_ = on;
  for (auto &[id, pad] : pads_) let_go(pad);
}

void PadControl::show_keyboard(bool on) {
  keyboard_ = on;
  for (auto &[id, pad] : pads_) let_go(pad);
}

void PadControl::let_go(Pad &pad) {
  for (const auto held = std::exchange(pad.held, {}); const auto &[key, action] : held) end(action, pad);
  pad.repeated.reset();
  pad.slow = false;
}

void PadControl::hear(const std::string &id, const PadEvent &event, Clock::time_point now) {
  const auto it = pads_.find(id);
  if (it == pads_.end()) return;
  Pad &pad = it->second;
  if (const auto *move = std::get_if<PadMove>(&event)) {
    pad.sticks[static_cast<std::size_t>(move->axis)] = move->to;
    tilt(id, pad, now);
    if (!last_ && busy()) last_ = now;
    return;
  }
  const auto [key, down] = std::get<PadPress>(event);
  if (key == PadKey::Home) {
    if (settings_.home) home(id, pad, down, now);
  } else if (down) {
    press(id, pad, key, now);
  } else {
    release(pad, key);
  }
}

// Pressed once it does nothing here: that is for Steam (Big Picture, its overlay) and for games.
void PadControl::home(const std::string &id, Pad &pad, bool down, Clock::time_point now) {
  if (down) {
    pad.home_since = now;
    return;
  }
  if (!std::exchange(pad.home_since, {})) return;  // it was held, and has done what it does then
  if (overlay_) return out_.toggle_overlay();
  const auto before = std::exchange(pad.home_tapped, now);
  if (!before || now - *before > kTwice) return;
  pad.home_tapped.reset();
  set_mouse(id, !pad.mouse);
}

void PadControl::press(const std::string &id, Pad &pad, PadKey key, Clock::time_point now) {
  std::string action;
  if (overlay_ && !keyboard_) {
    tap(overlay_keys(key));
    if (key == PadKey::North) out_.toggle_keyboard();
  } else if (keyboard_) {
    const std::string usual = settings_.profile_of(id).action(key);
    // The one that has opened it closes it, whichever that is.
    if (usual == "keyboard") action = usual;
    else out_.type(key);
  } else if (pad.mouse || key == PadKey::Extra) {  // that one is for pictures, and no game has it
    action = settings_.profile_of(id).action(key);
  }
  if (is_cross(key) && (overlay_ || keyboard_ || pad.mouse)) {
    pad.repeated = {key, now + kFirstRepeat};
    if (!last_) last_ = now;
  }
  if (action.empty() || action == "nothing") return;
  pad.held[key] = action;
  begin(action, pad);
}

// Only for a moment: a key that stays down is repeated by the X server as well, and a switch
// would go on and off.
void PadControl::tap(const std::string &keys) {
  if (keys.empty()) return;
  out_.keys(keys, true);
  out_.keys(keys, false);
}

// The left stick does in the overlay and on the keyboard what the cross does.
void PadControl::tilt(const std::string &id, Pad &pad, Clock::time_point now) {
  constexpr double kFrom = 0.6, kUntil = 0.4;
  const double x = pad.sticks[0], y = pad.sticks[1], most = std::max(std::abs(x), std::abs(y));
  std::optional<PadKey> to = pad.tilted;
  if (most < kUntil || !(overlay_ || keyboard_)) to.reset();
  else if (most > kFrom) to = std::abs(x) > std::abs(y) ? (x < 0 ? PadKey::Left : PadKey::Right) : (y < 0 ? PadKey::Up : PadKey::Down);
  if (to == pad.tilted) return;
  if (const auto before = std::exchange(pad.tilted, to)) release(pad, *before);
  if (to) press(id, pad, *to, now);
}

void PadControl::release(Pad &pad, PadKey key) {
  if (pad.repeated && pad.repeated->first == key) pad.repeated.reset();
  const auto held = pad.held.find(key);
  if (held == pad.held.end()) return;
  const std::string action = std::move(held->second);
  pad.held.erase(held);
  end(action, pad);
}

void PadControl::begin(const std::string &action, Pad &pad) {
  if (const int button = button_of(action)) return out_.button(button, true);
  if (const std::string keys = keys_of(action); !keys.empty()) return out_.keys(keys, true);
  if (action.starts_with(kPadRunAction)) return out_.run(action.substr(kPadRunAction.size()));
  if (action == "slow") pad.slow = true;
  if (action == "keyboard") out_.toggle_keyboard();
  if (action == "overlay") out_.toggle_overlay();
  if (action == "mouse") toggle_mouse();
}

void PadControl::end(const std::string &action, Pad &pad) {
  if (const int button = button_of(action)) return out_.button(button, false);
  if (const std::string keys = keys_of(action); !keys.empty()) return out_.keys(keys, false);
  if (action == "slow") pad.slow = false;
}

// From the edge of what doesn't count, and finer near the middle than at the end.
double PadControl::part(const PadProfile &profile, double value) const {
  constexpr double kPercent = 100, kCurve = 1.8;
  const double dead = profile.dead / kPercent, size = std::abs(value);
  if (size <= dead) return 0;
  return std::copysign(std::pow(std::min((size - dead) / (1 - dead), 1.0), kCurve), value);
}

// The sticks are for what is open: with the keyboard or the overlay the pointer would wander about.
bool PadControl::steers(const Pad &pad) const { return pad.mouse && !overlay_ && !keyboard_; }

bool PadControl::busy() const {
  return std::ranges::any_of(pads_, [this](const auto &one) {
    const auto &[id, pad] = one;
    if (pad.home_since || pad.repeated) return true;
    if (!steers(pad)) return false;
    const PadProfile &profile = settings_.profile_of(id);
    return std::ranges::any_of(pad.sticks, [&](double stick) { return part(profile, stick) != 0; });
  });
}

void PadControl::steer(const std::string &id, Pad &pad, double seconds) {
  const PadProfile &profile = settings_.profile_of(id);
  constexpr double kPercent = 100;
  const std::size_t pointer = profile.swapped ? 2 : 0, wheel = profile.swapped ? 0 : 2;
  const double speed = kPixels * seconds * profile.speed / kPercent * (pad.slow ? kSlow : 1);
  pad.x += part(profile, pad.sticks[pointer]) * speed;
  pad.y += part(profile, pad.sticks[pointer + 1]) * speed;
  const int x = static_cast<int>(pad.x), y = static_cast<int>(pad.y);
  pad.x -= x;
  pad.y -= y;
  if (x != 0 || y != 0) out_.move(x, y);
  const double steps = kSteps * seconds * profile.scrolling / kPercent;
  const auto turn = [this](double &so_far, double more, int less_button, int more_button) {
    so_far = more == 0 ? 0 : so_far + more;
    for (; std::abs(so_far) >= 1; so_far -= std::copysign(1, so_far)) {
      const int button = so_far < 0 ? less_button : more_button;
      out_.button(button, true);
      out_.button(button, false);
    }
  };
  turn(pad.wheel_x, part(profile, pad.sticks[wheel]) * steps, kWheelLeft, kWheelRight);
  turn(pad.wheel_y, part(profile, pad.sticks[wheel + 1]) * steps, kWheelUp, kWheelDown);
}

void PadControl::tick(Clock::time_point now) {
  constexpr double kLongest = 0.1;  // after a pause it must not jump
  const double seconds = last_ ? std::min(std::chrono::duration<double>(now - *last_).count(), kLongest) : 0;
  last_ = now;
  bool overlay = false;
  for (auto &[id, pad] : pads_) {
    if (pad.home_since && now - *pad.home_since >= kHoldHome) {
      pad.home_since.reset();
      pad.home_tapped.reset();
      overlay = true;
    }
    if (pad.repeated && now >= pad.repeated->second) {
      pad.repeated->second = now + kNextRepeat;
      const auto held = pad.held.find(pad.repeated->first);
      if (held != pad.held.end()) {
        end(held->second, pad);
        begin(held->second, pad);
      } else if (keyboard_) {
        out_.type(pad.repeated->first);
      } else if (overlay_) {
        tap(overlay_keys(pad.repeated->first));
      }
    }
    if (steers(pad)) steer(id, pad, seconds);
  }
  if (!busy()) last_.reset();
  if (overlay) out_.toggle_overlay();
}

}  // namespace nde
