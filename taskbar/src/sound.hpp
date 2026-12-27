// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The loudness of the default output, through PulseAudio's protocol, which
// PipeWire speaks as well.
#pragma once

#include <functional>
#include <memory>

namespace nde {

class Sound {
 public:
  struct State {
    bool available = false, muted = false;
    int percent = 0;  // may be over 100
    bool operator==(const State &) const = default;
  };

  explicit Sound(std::function<void()> changed);
  ~Sound();
  Sound(const Sound &) = delete;
  Sound &operator=(const Sound &) = delete;

  State state() const;
  void set_percent(int percent);  // also makes it audible again
  void set_muted(bool muted);

 private:
  struct Link;
  std::shared_ptr<Link> link_;
};

}  // namespace nde
