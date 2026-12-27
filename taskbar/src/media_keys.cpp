// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "media_keys.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Shell_Window.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/XF86keysym.h>

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"

namespace nde {

namespace {

constexpr const char *kPlayerPrefix = "org.mpris.MediaPlayer2.";
constexpr const char *kPlayerPath = "/org/mpris/MediaPlayer2";
constexpr const char *kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr int kStep = 5;  // percent
constexpr int kFull = 100;

}  // namespace

// A pill above the taskbar: a symbol, a meter and a number.
class LevelView : public N_Shell_Window {
 public:
  LevelView() : N_Shell_Window(kWidth, kHeight) {
    copy_label(_("Level"));
    end();
    layer(OVERLAY);
    edges(EDGE_BOTTOM);
    constexpr int kAbove = 24;
    gap(0, 0, 0, kAbove);
    keyboard(KEYBOARD_NEVER);
    screen(0);
    color(N_Relief::color(RELIEF_PLANE));
  }
  ~LevelView() override { Ntk::remove_timeout(on_end, this); }

  void show_level(N_Image *icon, int percent, bool off) {
    icon_ = icon;
    percent_ = percent;
    off_ = off;
    constexpr double kSeconds = 1.6;
    Ntk::remove_timeout(on_end, this);
    Ntk::add_timeout(kSeconds, on_end, this);
    if (!shown()) {
      show();
      round_window(*this, kHeight / 2, Height::Window);
    }
    redraw();
  }

 protected:
  void draw() override {
    constexpr int kIconAt = 20, kMeterAt = 56, kMeterHeight = 6, kNumber = 60;
    n_rectf(0, 0, w(), h(), color());
    if (icon_) icon_->draw(kIconAt, (h() - icon_->h()) / 2);
    const int width = w() - kMeterAt - kNumber, y = (h() - kMeterHeight) / 2;
    N_Theme::fill_rounded(kMeterAt, y, width, kMeterHeight, kMeterHeight / 2.0,
                          N_Relief::color(RELIEF_LINE));
    const int part = width * std::clamp(percent_, 0, kFull) / kFull;
    if (part > 0)
      N_Theme::fill_rounded(kMeterAt, y, std::max(part, kMeterHeight), kMeterHeight, kMeterHeight / 2.0,
                            N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_ACCENT));
    n_color(N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_TEXT));
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_draw((std::to_string(percent_) + "%").c_str(), w() - kNumber, 0, kNumber - 16, h(), NTK_ALIGN_RIGHT,
           nullptr, 0);
  }

 private:
  static constexpr int kWidth = 300, kHeight = 52;
  static void on_end(void *self) { static_cast<LevelView *>(self)->hide(); }

  N_Image *icon_ = nullptr;
  int percent_ = 0;
  bool off_ = false;
};

MediaKeys::MediaKeys(Sources &sources) : sources_(sources) {
  N_Group::current(nullptr);
  view_ = std::make_unique<LevelView>();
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
  view_->show_level(find_icon(sound_icon(sound), kIcon), sound.percent, sound.muted);
}

void MediaKeys::change_brightness(int step) {
  sources_.brightness.refresh();
  if (!sources_.brightness.available()) return;
  constexpr int kLeast = 1;  // the screen isn't switched off
  const int percent = std::clamp(sources_.brightness.percent() + step, kLeast, kFull);
  sources_.brightness.set_percent(percent);
  constexpr int kIcon = 22;
  view_->show_level(first_icon({"display-brightness-symbolic", "brightness-display-symbolic"}, kIcon),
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
