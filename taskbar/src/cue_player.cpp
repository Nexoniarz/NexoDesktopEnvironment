// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "cue_player.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include "send_cue.hpp"

namespace nde {

namespace {

// Of the same sound: more of them are noise, and any program can send them.
constexpr std::chrono::milliseconds kApart{80};

}  // namespace

CuePlayer::CuePlayer(Sound &sound, const SettingsClient &settings)
    : sound_(sound), settings_(settings), name_(XInternAtom(n_display, kCueSelection, False)),
      window_(XCreateSimpleWindow(n_display, RootWindow(n_display, n_screen), 0, 0, 1, 1, 0, 0, 0)) {
  XSetSelectionOwner(n_display, name_, window_, CurrentTime);
  Ntk::add_system_handler(on_event, this);
}

CuePlayer::~CuePlayer() {
  Ntk::remove_system_handler(on_event);
  XDestroyWindow(n_display, window_);  // the selection has no owner then
}

int CuePlayer::on_event(void *event, void *self) {
  return static_cast<CuePlayer *>(self)->handle(*static_cast<const XEvent *>(event)) ? 1 : 0;
}

bool CuePlayer::handle(const XEvent &event) {
  if (event.type != ClientMessage || event.xclient.window != window_) return false;
  const long number = event.xclient.data.l[0];
  if (event.xclient.message_type == name_ && event.xclient.format == 32 && number >= 0 &&
      number < static_cast<long>(kCues.size()))
    play(kCues.at(static_cast<std::size_t>(number)));
  return true;
}

void CuePlayer::play(Cue cue) {
  if (!settings_.on(kSoundEffects) || (cue == Cue::Click && !settings_.on(kSoundClicks))) return;
  const auto now = std::chrono::steady_clock::now();
  auto &last = played_.at(static_cast<std::size_t>(cue));
  if (now - last < kApart) return;
  last = now;
  sound_.play(cue);
}

}  // namespace nde
