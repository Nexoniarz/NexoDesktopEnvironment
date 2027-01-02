// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Controllers for games: their keys by where they are, and what the kernel's
// numbers mean. Nothing in here needs a device.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace nde {

// By place, as what is written on them differs: South is A on one, B or a cross on others.
enum class PadKey : std::uint8_t {
  South, East, West, North, LeftShoulder, RightShoulder, LeftTrigger, RightTrigger, Select, Start, Home,
  LeftStick, RightStick, Up, Down, Left, Right, Extra
};
constexpr std::array<std::pair<PadKey, std::string_view>, 18> kPadKeys{{
    {PadKey::South, "south"}, {PadKey::East, "east"}, {PadKey::West, "west"}, {PadKey::North, "north"},
    {PadKey::LeftShoulder, "left-shoulder"}, {PadKey::RightShoulder, "right-shoulder"},
    {PadKey::LeftTrigger, "left-trigger"}, {PadKey::RightTrigger, "right-trigger"},
    {PadKey::Select, "select"}, {PadKey::Start, "start"}, {PadKey::Home, "home"},
    {PadKey::LeftStick, "left-stick"}, {PadKey::RightStick, "right-stick"},
    {PadKey::Up, "up"}, {PadKey::Down, "down"}, {PadKey::Left, "left"}, {PadKey::Right, "right"},
    {PadKey::Extra, "extra"}}};  // for pictures: Share, Create or Capture
std::optional<PadKey> pad_key_by_name(std::string_view name);
constexpr std::string_view name_of(PadKey key) { return kPadKeys[static_cast<std::size_t>(key)].second; }

enum class PadAxis : std::uint8_t { LeftX, LeftY, RightX, RightY };  // from -1 to 1; right and down are more

enum class PadKind : std::uint8_t { Xbox, PlayStation, Nintendo, Other };
constexpr std::array<std::pair<PadKind, std::string_view>, 4> kPadKinds{{
    {PadKind::Xbox, "xbox"}, {PadKind::PlayStation, "playstation"}, {PadKind::Nintendo, "nintendo"}, {PadKind::Other, "other"}}};

// By the numbers of who made it, and by its name for the many that are made like another.
PadKind pad_kind(unsigned vendor, std::string_view name);

// What is written on the key: "A", "Cross" and so on.
std::string pad_key_label(PadKey key, PadKind kind);

struct PadInfo {
  std::string id;    // of this one: its serial number, or else its model
  std::string name;  // the maker's
  PadKind kind = PadKind::Other;
  bool operator==(const PadInfo &) const = default;
};

struct PadPress {
  PadKey key;
  bool down;
  bool operator==(const PadPress &) const = default;
};
struct PadMove {
  PadAxis axis;
  double to;
  bool operator==(const PadMove &) const = default;
};
using PadEvent = std::variant<PadPress, PadMove>;

// Turns the events of a device into those above.
class PadReader {
 public:
  struct Range {
    int least = 0, most = 0;
  };
  // `xbox_codes`: the driver xpad calls the left key by the name of the upper one.
  PadReader(std::map<std::uint16_t, Range> axes, bool xbox_codes);

  std::vector<PadEvent> key(std::uint16_t code, bool down) const;
  std::vector<PadEvent> axis(std::uint16_t code, int value);

  // Whether a device with these keys is one of ours, and not a joystick for planes.
  static bool is_pad(const std::vector<std::uint16_t> &keys);

 private:
  void trigger(PadKey key, double part, std::vector<PadEvent> &out);
  void hat(PadKey less, PadKey more, int value, int &now, std::vector<PadEvent> &out) const;

  const std::map<std::uint16_t, Range> axes_;
  const bool xbox_codes_, right_is_r_;  // the right stick is on RX and RY
  std::map<PadKey, bool> triggers_;
  int across_ = 0, along_ = 0;  // where the cross is pressed
};

}  // namespace nde
