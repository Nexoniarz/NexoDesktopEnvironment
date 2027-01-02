// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Asks what is paired with a Logitech receiver how full its battery is, in
// HID++ 2.0. The kernel does so for older receivers, but not for Logi Bolt.
// Only what is sent and received; the device file is receiver_batteries.hpp.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "batteries.hpp"

namespace nde {

class HidppReceiver {
 public:
  static constexpr int kMostPaired = 6;
  using Send = std::function<void(std::span<const std::uint8_t>)>;

  // `id` is the receiver's, for those of the batteries.
  HidppReceiver(std::string id, Send send) : id_(std::move(id)), send_(std::move(send)) {}

  void ask();        // all of them, one after the other
  void no_answer();  // to the last question: that device sleeps, or isn't there. The next one is asked.
  void read(std::span<const std::uint8_t> message);

  bool waiting() const { return !queue_.empty(); }
  bool knows_any() const { return !batteries_.empty(); }
  std::vector<Battery> batteries() const;  // a sleeping one keeps what it has told last

 private:
  enum class Step : std::uint8_t { Unified, Levels, NameFeature, NameLength, Name, Kind, Status };
  struct Known {
    std::string name;
    Battery::Kind kind = Battery::Kind::Other;
  };

  void start_next();
  void next_device();
  void find_feature(std::uint16_t feature);
  void call(std::uint8_t feature, std::uint8_t function, std::uint8_t parameter = 0);
  void answered(std::span<const std::uint8_t> values);
  void ask_status();
  void got_status(std::span<const std::uint8_t> values);

  const std::string id_;
  const Send send_;
  std::deque<std::uint8_t> queue_;  // the first one is being asked
  Step step_ = Step::Unified;
  std::uint8_t battery_feature_ = 0, name_feature_ = 0, called_feature_ = 0, called_function_ = 0;
  bool unified_ = false;
  std::size_t name_length_ = 0;
  std::string name_;
  std::map<std::uint8_t, Known> known_;
  std::map<std::uint8_t, Battery> batteries_;
};

}  // namespace nde
