// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "send_cue.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Menu_.H>
#include <NTK/N_Menu_Window.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

namespace nde {

void send_cue(Cue cue) {
  if (!n_display) return;
  const Atom name = XInternAtom(n_display, kCueSelection, False);
  const Window player = XGetSelectionOwner(n_display, name);
  if (player == None) return;
  XEvent event{};
  event.xclient.type = ClientMessage;
  event.xclient.window = player;
  event.xclient.message_type = name;
  event.xclient.format = 32;
  event.xclient.data.l[0] = static_cast<long>(cue);
  XSendEvent(n_display, player, False, NoEventMask, &event);
  XFlush(n_display);
}

namespace {

N_Event_Dispatch dispatch_before = nullptr;

// Asked before the press is handled: a menu has an event loop of its own, and
// the sound would come when it is closed.
bool is_press_of_a_key(int event) {
  if (event != NTK_PUSH) return false;
  if (dynamic_cast<const N_Menu_Window *>(Ntk::grab())) return true;
  const N_Widget *const below = Ntk::belowmouse();
  return below && below->active_r() && (dynamic_cast<const N_Button *>(below) || dynamic_cast<const N_Menu_ *>(below));
}

int dispatch(int event, N_Window *window) {
  if (is_press_of_a_key(event)) send_cue(Cue::Click);
  return dispatch_before ? dispatch_before(event, window) : Ntk::handle_(event, window);
}

}  // namespace

void click_on_presses() {
  static const bool done = [] {
    dispatch_before = Ntk::event_dispatch();
    Ntk::event_dispatch(dispatch);
    return true;
  }();
  static_cast<void>(done);
}

}  // namespace nde
