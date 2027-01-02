// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The one question to Edifier's headphones. From the notes on their protocol in
// github.com/BagasKuning/w830nb-linux (no code of it), and tried on a WH950NB.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace nde {

// The service that answers. Nothing else is ever connected to: another one takes new firmware.
constexpr const char *kEdifierService = "edf00000-edfe-dfed-fedf-edfedfedfedf";

// Start, form, command, length (two bytes), values, and the sum of all that.
constexpr std::uint8_t kEdifierQuestion = 0xAA, kEdifierAnswer = 0xBB, kEdifierForm = 0xEC, kEdifierBattery = 0xD0;
constexpr std::array<std::uint8_t, 6> kAskEdifierBattery{
    kEdifierQuestion, kEdifierForm, kEdifierBattery, 0, 0,
    static_cast<std::uint8_t>(kEdifierQuestion + kEdifierForm + kEdifierBattery)};

// The percentage, if the answer is in what has been received so far.
constexpr std::optional<int> edifier_battery(std::string_view received) {
  constexpr std::size_t kHead = 5;
  constexpr std::uint8_t kHidden = 0xA5;  // values are mixed with it
  const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(received[at]); };
  for (std::size_t start = 0; start + kHead < received.size(); ++start) {
    if (byte(start) != kEdifierAnswer || byte(start + 1) != kEdifierForm) continue;
    const std::size_t length = static_cast<std::size_t>(byte(start + 3)) << 8 | byte(start + 4);
    if (received.size() - start <= kHead + length) continue;
    std::uint8_t sum = 0;
    for (std::size_t i = 0; i < kHead + length; ++i) sum = static_cast<std::uint8_t>(sum + byte(start + i));
    if (sum != byte(start + kHead + length) || byte(start + 2) != kEdifierBattery || length != 1) continue;
    constexpr int kWhole = 100;
    const int percent = byte(start + kHead) ^ kHidden;
    if (percent <= kWhole) return percent;
  }
  return std::nullopt;
}

}  // namespace nde
