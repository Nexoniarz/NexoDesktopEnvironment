// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pad.hpp"

#include <algorithm>

#include "i18n.hpp"

namespace nde {

namespace {

// Of the kernel's input-event-codes.h. Not included, as this is built where there is none too.
constexpr std::uint16_t kSouth = 0x130, kEast = 0x131, kNorth = 0x133, kWest = 0x134, kThirdRow = 0x135;
constexpr std::uint16_t kTL = 0x136, kTR = 0x137, kTL2 = 0x138, kTR2 = 0x139, kSelect = 0x13a, kStart = 0x13b, kMode = 0x13c,
                        kThumbL = 0x13d, kThumbR = 0x13e;
constexpr std::uint16_t kUp = 0x220, kDown = 0x221, kLeft = 0x222, kRight = 0x223, kRecord = 167;
constexpr std::uint16_t kX = 0, kY = 1, kZ = 2, kRX = 3, kRY = 4, kRZ = 5, kGas = 9, kBrake = 10, kHatX = 16, kHatY = 17;

constexpr unsigned kMicrosoft = 0x045e, kSony = 0x054c, kNintendo = 0x057e;

}  // namespace

std::optional<PadKey> pad_key_by_name(std::string_view name) {
  const auto it = std::ranges::find(kPadKeys, name, &std::pair<PadKey, std::string_view>::second);
  return it == kPadKeys.end() ? std::nullopt : std::optional(it->first);
}

PadKind pad_kind(unsigned vendor, std::string_view name) {
  if (vendor == kMicrosoft) return PadKind::Xbox;
  if (vendor == kSony) return PadKind::PlayStation;
  if (vendor == kNintendo) return PadKind::Nintendo;
  std::string low(name);
  std::ranges::transform(low, low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  const auto has = [&low](std::initializer_list<std::string_view> words) {
    return std::ranges::any_of(words, [&low](std::string_view word) { return low.find(word) != std::string::npos; });
  };
  if (has({"xbox", "x-box", "xinput", "x360"})) return PadKind::Xbox;
  if (has({"playstation", "dualshock", "dualsense", "ps3", "ps4", "ps5"})) return PadKind::PlayStation;
  if (has({"nintendo", "switch", "joy-con", "joycon"})) return PadKind::Nintendo;
  return PadKind::Other;
}

std::string pad_key_label(PadKey key, PadKind kind) {
  const bool sony = kind == PadKind::PlayStation, nintendo = kind == PadKind::Nintendo;
  switch (key) {
    // TRANSLATORS: the sign on a key of a PlayStation controller
    case PadKey::South: return sony ? _("Cross") : nintendo ? "B" : "A";
    // TRANSLATORS: the sign on a key of a PlayStation controller
    case PadKey::East: return sony ? _("Circle") : nintendo ? "A" : "B";
    // TRANSLATORS: the sign on a key of a PlayStation controller
    case PadKey::West: return sony ? _("Square") : nintendo ? "Y" : "X";
    // TRANSLATORS: the sign on a key of a PlayStation controller
    case PadKey::North: return sony ? _("Triangle") : nintendo ? "X" : "Y";
    case PadKey::LeftShoulder: return sony ? "L1" : nintendo ? "L" : "LB";
    case PadKey::RightShoulder: return sony ? "R1" : nintendo ? "R" : "RB";
    case PadKey::LeftTrigger: return sony ? "L2" : nintendo ? "ZL" : "LT";
    case PadKey::RightTrigger: return sony ? "R2" : nintendo ? "ZR" : "RT";
    case PadKey::Select: return sony ? "Create" : nintendo ? "−" : "View";
    case PadKey::Start: return sony ? "Options" : nintendo ? "+" : "Menu";
    case PadKey::Home: return sony ? "PS" : kind == PadKind::Xbox ? "Xbox" : "Home";
    case PadKey::LeftStick: return _("Left stick, pressed");
    case PadKey::RightStick: return _("Right stick, pressed");
    case PadKey::Up: return _("Cross up");
    case PadKey::Down: return _("Cross down");
    case PadKey::Left: return _("Cross left");
    case PadKey::Right: return _("Cross right");
    case PadKey::Extra: return sony ? _("Touchpad, pressed") : nintendo ? "Capture" : "Share";
  }
  return {};
}

PadReader::PadReader(std::map<std::uint16_t, Range> axes, bool xbox_codes)
    : axes_(std::move(axes)), xbox_codes_(xbox_codes), right_is_r_(axes_.contains(kRX) && axes_.contains(kRY)) {}

bool PadReader::is_pad(const std::vector<std::uint16_t> &keys) {
  return std::ranges::find(keys, kSouth) != keys.end() && std::ranges::find(keys, kEast) != keys.end();
}

std::vector<PadEvent> PadReader::key(std::uint16_t code, bool down) const {
  const auto known = [this](std::uint16_t c) -> std::optional<PadKey> {
    switch (c) {
      case kSouth: return PadKey::South;
      case kEast: return PadKey::East;
      case kNorth: return xbox_codes_ ? PadKey::West : PadKey::North;
      case kWest: return xbox_codes_ ? PadKey::North : PadKey::West;
      case kTL: return PadKey::LeftShoulder;
      case kTR: return PadKey::RightShoulder;
      // Where the triggers are axes as well, those tell.
      case kTL2: return axes_.contains(kZ) && right_is_r_ ? std::nullopt : std::optional(PadKey::LeftTrigger);
      case kTR2: return axes_.contains(kRZ) && right_is_r_ ? std::nullopt : std::optional(PadKey::RightTrigger);
      case kSelect: return PadKey::Select;
      case kStart: return PadKey::Start;
      case kMode: return PadKey::Home;
      case kThumbL: return PadKey::LeftStick;
      case kThumbR: return PadKey::RightStick;
      case kUp: return PadKey::Up;
      case kDown: return PadKey::Down;
      case kLeft: return PadKey::Left;
      case kRight: return PadKey::Right;
      case kThirdRow:
      case kRecord: return PadKey::Extra;
      default: return std::nullopt;
    }
  }(code);
  if (!known) return {};
  return {PadPress{*known, down}};
}

// Pressed beyond the half, and let go a good deal before it, so that it doesn't tremble between.
void PadReader::trigger(PadKey key, double part, std::vector<PadEvent> &out) {
  constexpr double kPressed = 0.5, kLetGo = 0.3;
  bool &down = triggers_[key];
  if (down ? part >= kLetGo : part <= kPressed) return;
  down = !down;
  out.emplace_back(PadPress{key, down});
}

void PadReader::hat(PadKey less, PadKey more, int value, int &now, std::vector<PadEvent> &out) const {
  const int next = value < 0 ? -1 : value > 0 ? 1 : 0;
  if (next == now) return;
  if (now != 0) out.emplace_back(PadPress{now < 0 ? less : more, false});
  if (next != 0) out.emplace_back(PadPress{next < 0 ? less : more, true});
  now = next;
}

std::vector<PadEvent> PadReader::axis(std::uint16_t code, int value) {
  std::vector<PadEvent> out;
  if (code == kHatX) {
    hat(PadKey::Left, PadKey::Right, value, across_, out);
    return out;
  }
  if (code == kHatY) {
    hat(PadKey::Up, PadKey::Down, value, along_, out);
    return out;
  }
  const auto range = axes_.find(code);
  if (range == axes_.end() || range->second.most <= range->second.least) return out;
  const double least = range->second.least, most = range->second.most;
  const double part = std::clamp((value - least) / (most - least), 0.0, 1.0);
  const auto stick = [&](PadAxis axis) { out.emplace_back(PadMove{axis, part * 2 - 1}); };
  switch (code) {
    case kX: stick(PadAxis::LeftX); break;
    case kY: stick(PadAxis::LeftY); break;
    case kRX: stick(PadAxis::RightX); break;
    case kRY: stick(PadAxis::RightY); break;
    case kZ: right_is_r_ ? trigger(PadKey::LeftTrigger, part, out) : stick(PadAxis::RightX); break;
    case kRZ: right_is_r_ ? trigger(PadKey::RightTrigger, part, out) : stick(PadAxis::RightY); break;
    case kBrake: trigger(PadKey::LeftTrigger, part, out); break;
    case kGas: trigger(PadKey::RightTrigger, part, out); break;
    default: break;
  }
  return out;
}

}  // namespace nde
