// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Plays the sounds that the programs of the desktop ask for; see send_cue.hpp.
#pragma once

#include <X11/Xlib.h>

#include <array>
#include <chrono>

#include "cues.hpp"
#include "settings_client.hpp"
#include "sound.hpp"

namespace nde {

class CuePlayer {
 public:
  CuePlayer(Sound &sound, const SettingsClient &settings);
  ~CuePlayer();
  CuePlayer(const CuePlayer &) = delete;
  CuePlayer &operator=(const CuePlayer &) = delete;

 private:
  bool handle(const XEvent &event);
  void play(Cue cue);
  static int on_event(void *event, void *self);

  Sound &sound_;
  const SettingsClient &settings_;
  Atom name_;
  Window window_;
  std::array<std::chrono::steady_clock::time_point, kCues.size()> played_{};
};

}  // namespace nde
