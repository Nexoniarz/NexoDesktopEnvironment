// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "media_keys.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/XF86keysym.h>

#include <algorithm>
#include <utility>

#include "icons.hpp"
#include "send_cue.hpp"

namespace nde {

namespace {

constexpr int kStep = 5;  // percent
constexpr int kFull = 100;

struct FreeX {
  void operator()(KeySym *data) const noexcept { XFree(data); }
};

}  // namespace

MediaKeys::MediaKeys(Sources &sources, Osd &osd, std::function<void()> level_shown)
    : sources_(sources), osd_(osd), level_shown_(std::move(level_shown)) {
  grab();
  Ntk::add_system_handler(on_event, this);
}

MediaKeys::~MediaKeys() {
  Ntk::remove_system_handler(on_event);
  XUngrabKey(n_display, AnyKey, AnyModifier, RootWindow(n_display, n_screen));
}

void MediaKeys::grab() {
  // Headphones have one button, and send "play" or "pause" by what they believe is going on.
  // They are often wrong, so both do what is meant: the other of the two.
  static constexpr std::pair<KeySym, Key> kKeys[] = {
      {XF86XK_AudioRaiseVolume, Key::Louder}, {XF86XK_AudioLowerVolume, Key::Quieter},
      {XF86XK_AudioMute, Key::Mute}, {XF86XK_MonBrightnessUp, Key::Brighter},
      {XF86XK_MonBrightnessDown, Key::Darker}, {XF86XK_AudioPlay, Key::Play},
      {XF86XK_AudioPause, Key::Play}, {XF86XK_AudioStop, Key::Stop},
      {XF86XK_AudioNext, Key::Next}, {XF86XK_AudioPrev, Key::Previous}};
  const Window root = RootWindow(n_display, n_screen);
  XUngrabKey(n_display, AnyKey, AnyModifier, root);
  keys_.clear();
  // Another program may have some of them; then those are its.
  const XErrorHandler before = XSetErrorHandler([](Display *, XErrorEvent *) { return 0; });
  // Several keys can have the same symbol: that of a keyboard and that of headphones, for one.
  int first = 0, last = 0, each = 0;
  XDisplayKeycodes(n_display, &first, &last);
  const std::unique_ptr<KeySym, FreeX> symbols(
      XGetKeyboardMapping(n_display, static_cast<KeyCode>(first), last - first + 1, &each));
  for (int code = first; symbols && each > 0 && code <= last; ++code) {
    const KeySym symbol = symbols.get()[(code - first) * each];
    const auto it = std::ranges::find(kKeys, symbol, &std::pair<KeySym, Key>::first);
    if (symbol == NoSymbol || it == std::end(kKeys)) continue;
    keys_.emplace(static_cast<KeyCode>(code), it->second);
    XGrabKey(n_display, code, AnyModifier, root, False, GrabModeAsync, GrabModeAsync);
  }
  XSync(n_display, False);
  XSetErrorHandler(before);
}

int MediaKeys::on_event(void *event, void *self) {
  return static_cast<MediaKeys *>(self)->handle(*static_cast<XEvent *>(event)) ? 1 : 0;
}

bool MediaKeys::handle(XEvent &event) {
  if (event.type == MappingNotify) {
    XRefreshKeyboardMapping(&event.xmapping);
    if (event.xmapping.request != MappingPointer) grab();
    return false;  // NTK wants to know as well
  }
  if ((event.type != KeyPress && event.type != KeyRelease) ||
      event.xkey.window != RootWindow(n_display, n_screen))
    return false;
  const auto it = keys_.find(static_cast<KeyCode>(event.xkey.keycode));
  if (it == keys_.end()) return false;
  if (event.type == KeyPress) press(it->second);
  return true;
}

void MediaKeys::press(Key key) {
  switch (key) {
    case Key::Louder: return change_volume(kStep);
    case Key::Quieter: return change_volume(-kStep);
    case Key::Mute: {
      const Sound::State sound = sources_.sound.state();
      if (!sound.available) return;
      sources_.sound.set_muted(!sound.muted);
      return change_volume(0);
    }
    case Key::Brighter: return change_brightness(kStep);
    case Key::Darker: return change_brightness(-kStep);
    case Key::Play: return sources_.players.tell("PlayPause");
    case Key::Stop: return sources_.players.tell("Stop");
    case Key::Next: return sources_.players.tell("Next");
    case Key::Previous: return sources_.players.tell("Previous");
  }
}

void MediaKeys::change_volume(int step) {
  Sound::State sound = sources_.sound.state();
  if (!sound.available) return;
  if (step != 0) {
    // One that is louder than 100% already only gets quieter by this key.
    sound.percent = std::clamp(sound.percent + step, 0, std::max(kFull, sound.percent));
    sound.muted = false;
    sources_.sound.set_percent(sound.percent);
  }
  constexpr int kIcon = 22;
  level_shown_();
  osd_.show_level(find_icon(sound_icon(sound), kIcon), sound.percent, sound.muted);
  send_cue(Cue::Level);
}

void MediaKeys::change_brightness(int step) {
  sources_.brightness.refresh();
  if (!sources_.brightness.available()) return;
  constexpr int kLeast = 1;  // the screen isn't switched off
  const int percent = std::clamp(sources_.brightness.percent() + step, kLeast, kFull);
  sources_.brightness.set_percent(percent);
  constexpr int kIcon = 22;
  osd_.show_level(first_icon({"display-brightness-symbolic", "brightness-display-symbolic"}, kIcon),
                    percent, false);
}

}  // namespace nde
