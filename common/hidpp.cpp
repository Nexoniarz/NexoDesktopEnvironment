// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "hidpp.hpp"

#include <algorithm>
#include <utility>

namespace nde {

namespace {

// Messages: kind, device, feature, function with who asks, and the values.
constexpr std::uint8_t kShort = 0x10, kLong = 0x11;
constexpr std::size_t kShortSize = 7, kLongSize = 20, kHead = 4;
constexpr std::uint8_t kError1 = 0x8F, kError2 = 0xFF;  // in place of the feature
// Other programs may ask at the same time: answers carry this number. The kernel uses 1.
constexpr std::uint8_t kUs = 0x0A;
constexpr std::uint8_t kRoot = 0;  // the feature that tells where the others are

constexpr std::uint16_t kUnifiedBattery = 0x1004, kBatteryLevels = 0x1000, kDeviceName = 0x0005;
constexpr std::uint8_t kGetFeature = 0;
constexpr std::uint8_t kUnifiedStatus = 1, kLevelStatus = 0;
constexpr std::uint8_t kGetLength = 0, kGetName = 1, kGetKind = 2;
constexpr std::size_t kLongestName = 64;

// Without a number of their own, some tell only: critical, low, good, full (bits 0 to 3).
int percent_of_level(std::uint8_t level) {
  constexpr std::array<std::pair<std::uint8_t, int>, 4> kLevels{{{8, 100}, {4, 50}, {2, 20}, {1, 5}}};
  for (const auto &[bit, percent] : kLevels)
    if (level & bit) return percent;
  return -1;
}

Battery::Kind kind_of(std::uint8_t type) {
  using enum Battery::Kind;
  switch (type) {
    case 0:
    case 2: return Keyboard;  // 2: only the numbers
    case 3:
    case 5: return Mouse;  // 5: a trackball
    case 4: return Touchpad;
    default: return Other;
  }
}

}  // namespace

void HidppReceiver::ask() {
  if (waiting()) return;
  for (std::uint8_t device = 1; device <= kMostPaired; ++device) queue_.push_back(device);
  start_next();
}

void HidppReceiver::start_next() {
  if (queue_.empty()) return;
  step_ = Step::Unified;
  unified_ = true;
  find_feature(kUnifiedBattery);
}

void HidppReceiver::next_device() {
  queue_.pop_front();
  start_next();
}

void HidppReceiver::no_answer() {
  if (waiting()) next_device();
}

void HidppReceiver::call(std::uint8_t feature, std::uint8_t function, std::uint8_t parameter) {
  called_feature_ = feature;
  called_function_ = static_cast<std::uint8_t>(function << 4 | kUs);
  const std::array<std::uint8_t, kShortSize> message{kShort, queue_.front(), feature, called_function_, parameter, 0, 0};
  send_(message);
}

void HidppReceiver::find_feature(std::uint16_t feature) {
  called_feature_ = kRoot;
  called_function_ = kGetFeature << 4 | kUs;
  const std::array<std::uint8_t, kShortSize> message{kShort, queue_.front(), kRoot, called_function_,
                                                     static_cast<std::uint8_t>(feature >> 8), static_cast<std::uint8_t>(feature & 0xFF), 0};
  send_(message);
}

void HidppReceiver::read(std::span<const std::uint8_t> message) {
  if (!waiting() || message.size() < kShortSize || message[1] != queue_.front()) return;
  if ((message[0] != kShort || message.size() != kShortSize) && (message[0] != kLong || message.size() != kLongSize)) return;
  if (message[2] == kError1 || message[2] == kError2) {
    if (message[3] == called_feature_ && message[4] == called_function_) next_device();
    return;
  }
  if (message[2] == called_feature_ && message[3] == called_function_) answered(message.subspan(kHead));
}

void HidppReceiver::ask_status() {
  step_ = Step::Status;
  call(battery_feature_, unified_ ? kUnifiedStatus : kLevelStatus);
}

void HidppReceiver::answered(std::span<const std::uint8_t> values) {
  switch (step_) {
    case Step::Unified:
      if (values[0] == 0) {  // it has no such feature
        unified_ = false;
        step_ = Step::Levels;
        return find_feature(kBatteryLevels);
      }
      [[fallthrough]];
    case Step::Levels:
      if (values[0] == 0) return next_device();
      battery_feature_ = values[0];
      if (known_.contains(queue_.front())) return ask_status();
      step_ = Step::NameFeature;
      return find_feature(kDeviceName);
    case Step::NameFeature:
      if (values[0] == 0) return ask_status();
      name_feature_ = values[0];
      step_ = Step::NameLength;
      return call(name_feature_, kGetLength);
    case Step::NameLength:
      name_length_ = std::min<std::size_t>(values[0], kLongestName);
      name_.clear();
      step_ = Step::Name;
      return call(name_feature_, kGetName, 0);
    case Step::Name: {
      const auto part = values.first(std::min(values.size(), name_length_ - name_.size()));
      for (const std::uint8_t letter : part) {
        if (letter == 0) {
          name_length_ = name_.size();
          break;
        }
        name_ += static_cast<char>(letter);
      }
      if (name_.size() < name_length_) return call(name_feature_, kGetName, static_cast<std::uint8_t>(name_.size()));
      step_ = Step::Kind;
      return call(name_feature_, kGetKind);
    }
    case Step::Kind:
      known_[queue_.front()] = {.name = name_, .kind = kind_of(values[0])};
      return ask_status();
    case Step::Status: return got_status(values);
  }
}

void HidppReceiver::got_status(std::span<const std::uint8_t> values) {
  constexpr int kWhole = 100, kLow = 15;
  // Both have the percentage first and the state third; the second is a level, or when the next step comes.
  int percent = values[0];
  if (percent == 0 && unified_) percent = percent_of_level(values[1]);
  const bool charging = values[2] >= 1 && values[2] <= (unified_ ? 3 : 4);  // the others are errors
  const std::uint8_t device = queue_.front();
  if (percent >= 0 && percent <= kWhole) {
    const Known &known = known_[device];
    batteries_[device] = {.id = id_ + "/" + std::to_string(device), .kind = known.kind, .name = known.name,
                          .percent = percent, .charging = charging, .low = !charging && percent <= kLow};
  }
  next_device();
}

std::vector<Battery> HidppReceiver::batteries() const {
  std::vector<Battery> out;
  for (const auto &[device, battery] : batteries_) out.push_back(battery);
  return out;
}

}  // namespace nde
