// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pad_words.hpp"

#include <NTK/platform.H>

namespace nde {

bool tell_pads(PadWord word) {
  const Atom name = XInternAtom(n_display, "_NEXO_PADS", False);
  const Window owner = XGetSelectionOwner(n_display, name);
  if (owner == None) return false;
  XEvent event{};
  event.xclient.type = ClientMessage;
  event.xclient.window = owner;
  event.xclient.message_type = name;
  event.xclient.format = 32;
  event.xclient.data.l[0] = static_cast<long>(word);
  XSendEvent(n_display, owner, False, NoEventMask, &event);
  XFlush(n_display);
  return true;
}

}  // namespace nde
