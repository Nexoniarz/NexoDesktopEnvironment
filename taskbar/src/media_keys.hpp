// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The keys for sound, brightness and players, which work whatever window is in
// use.
#pragma once

#include <X11/Xlib.h>

#include <functional>
#include <map>

#include "osd.hpp"
#include "quick_panel.hpp"

namespace nde {

class MediaKeys {
 public:
  // `level_shown` when a key has changed how loud it is, before the server says so.
  MediaKeys(Sources &sources, Osd &osd, std::function<void()> level_shown);
  ~MediaKeys();
  MediaKeys(const MediaKeys &) = delete;
  MediaKeys &operator=(const MediaKeys &) = delete;

 private:
  enum class Key { Louder, Quieter, Mute, Brighter, Darker, Play, Stop, Next, Previous };

  void grab();
  bool handle(XEvent &event);
  void press(Key key);
  void change_volume(int step);
  void change_brightness(int step);
  static int on_event(void *event, void *self);

  Sources &sources_;
  Osd &osd_;
  std::function<void()> level_shown_;
  std::map<KeyCode, Key> keys_;
};

}  // namespace nde
