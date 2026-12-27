// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The keys for sound, brightness and players, which work whatever window is in
// use, and the picture that shows what they did.
#pragma once

#include <X11/Xlib.h>

#include <map>
#include <memory>
#include <string>

#include "dbus.hpp"
#include "quick_panel.hpp"

namespace nde {

class LevelView;

class MediaKeys {
 public:
  explicit MediaKeys(Sources &sources);
  ~MediaKeys();
  MediaKeys(const MediaKeys &) = delete;
  MediaKeys &operator=(const MediaKeys &) = delete;

 private:
  enum class Key { Louder, Quieter, Mute, Brighter, Darker, Play, Pause, Stop, Next, Previous };

  void grab();
  bool handle(XEvent &event);
  void press(Key key);
  void change_volume(int step);
  void change_brightness(int step);
  void tell_player(const std::string &method);
  static int on_event(void *event, void *self);

  Sources &sources_;
  std::map<KeyCode, Key> keys_;
  std::unique_ptr<LevelView> view_;
  std::unique_ptr<DBus> bus_;  // last: its answers use the others
};

}  // namespace nde
