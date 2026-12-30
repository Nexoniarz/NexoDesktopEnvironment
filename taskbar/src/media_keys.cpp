// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "media_keys.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/XF86keysym.h>

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

#include "icons.hpp"
#include "send_cue.hpp"

namespace nde {

namespace {

constexpr const char *kPlayerPrefix = "org.mpris.MediaPlayer2.";
constexpr const char *kPlayerPath = "/org/mpris/MediaPlayer2";
constexpr const char *kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr int kStep = 5;  // percent
constexpr int kFull = 100;

}  // namespace

MediaKeys::MediaKeys(Sources &sources, Osd &osd, std::function<void()> level_shown)
    : sources_(sources), osd_(osd), level_shown_(std::move(level_shown)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [](DBusMessage *) { return false; });
  } catch (const std::runtime_error &) {
    // No players then.
  }
  grab();
  Ntk::add_system_handler(on_event, this);
}

MediaKeys::~MediaKeys() {
  Ntk::remove_system_handler(on_event);
  XUngrabKey(n_display, AnyKey, AnyModifier, RootWindow(n_display, n_screen));
}

void MediaKeys::grab() {
  static constexpr std::pair<KeySym, Key> kKeys[] = {
      {XF86XK_AudioRaiseVolume, Key::Louder}, {XF86XK_AudioLowerVolume, Key::Quieter},
      {XF86XK_AudioMute, Key::Mute}, {XF86XK_MonBrightnessUp, Key::Brighter},
      {XF86XK_MonBrightnessDown, Key::Darker}, {XF86XK_AudioPlay, Key::Play},
      {XF86XK_AudioPause, Key::Pause}, {XF86XK_AudioStop, Key::Stop},
      {XF86XK_AudioNext, Key::Next}, {XF86XK_AudioPrev, Key::Previous}};
  const Window root = RootWindow(n_display, n_screen);
  XUngrabKey(n_display, AnyKey, AnyModifier, root);
  keys_.clear();
  // Another program may have some of them; then those are its.
  const XErrorHandler before = XSetErrorHandler([](Display *, XErrorEvent *) { return 0; });
  for (const auto &[symbol, key] : kKeys) {
    const KeyCode code = XKeysymToKeycode(n_display, symbol);
    if (code == 0 || !keys_.emplace(code, key).second) continue;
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
    case Key::Play: return tell_player("PlayPause");
    case Key::Pause: return tell_player("Pause");
    case Key::Stop: return tell_player("Stop");
    case Key::Next: return tell_player("Next");
    case Key::Previous: return tell_player("Previous");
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

// The player that plays, or else the first there is.
void MediaKeys::tell_player(const std::string &method) {
  if (!bus_) return;
  Message names = method_call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames");
  bus_->call(std::move(names), [this, method](DBusMessage *answer) {
    DBusMessageIter it, list;
    if (!answer || !dbus_message_iter_init(answer, &it) ||
        dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY)
      return;
    struct Search {
      std::size_t waiting = 0;
      std::string player;
      bool playing = false;
    };
    const auto search = std::make_shared<Search>();
    std::vector<std::string> players;
    for (dbus_message_iter_recurse(&it, &list);
         dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING; dbus_message_iter_next(&list))
      if (std::string name = read_string(&list); name.starts_with(kPlayerPrefix))
        players.push_back(std::move(name));
    search->waiting = players.size();
    for (const std::string &player : players) {
      Message ask = method_call(player, kPlayerPath, "org.freedesktop.DBus.Properties", "Get");
      const char *interface = kPlayer, *property = "PlaybackStatus";
      if (ask)
        dbus_message_append_args(ask.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_STRING, &property,
                                 DBUS_TYPE_INVALID);
      bus_->call(std::move(ask), [this, method, search, player](DBusMessage *status) {
        DBusMessageIter outer, inner;
        std::string state;
        if (status && dbus_message_iter_init(status, &outer) &&
            dbus_message_iter_get_arg_type(&outer) == DBUS_TYPE_VARIANT) {
          dbus_message_iter_recurse(&outer, &inner);
          state = read_string(&inner);
        }
        const bool playing = state == "Playing";
        if (!state.empty() && (search->player.empty() || (playing && !search->playing))) {
          search->player = player;
          search->playing = playing;
        }
        if (--search->waiting == 0 && !search->player.empty())
          bus_->send(method_call(search->player, kPlayerPath, kPlayer, method.c_str()));
      });
    }
  });
}

}  // namespace nde
