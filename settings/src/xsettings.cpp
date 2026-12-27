// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "xsettings.hpp"

#include <NTK/platform.H>
#include <X11/Xlib.h>

namespace nde {

namespace {

Atom selection() {
  return XInternAtom(n_display, ("_XSETTINGS_S" + std::to_string(n_screen)).c_str(), False);
}

}  // namespace

XSettings::XSettings() {
  if (XGetSelectionOwner(n_display, selection()) != None) return;
  window_ = XCreateSimpleWindow(n_display, RootWindow(n_display, n_screen), -1, -1, 1, 1, 0, 0, 0);
}

XSettings::~XSettings() {
  if (window_) XDestroyWindow(n_display, window_);  // and with it the selection
}

void XSettings::set(const std::map<std::string, std::string> &values) {
  if (!window_) return;
  const std::string text = xsettings_text(values, ++serial_);
  const Atom name = XInternAtom(n_display, "_XSETTINGS_SETTINGS", False);
  XChangeProperty(n_display, window_, name, name, 8, PropModeReplace,
                  reinterpret_cast<const unsigned char *>(text.data()), static_cast<int>(text.size()));
  if (serial_ > 1) return;
  // Only now that there is something to read.
  const Window root = RootWindow(n_display, n_screen);
  XSetSelectionOwner(n_display, selection(), window_, CurrentTime);
  if (XGetSelectionOwner(n_display, selection()) != window_) return;
  XEvent event{};
  event.xclient.type = ClientMessage;
  event.xclient.window = root;
  event.xclient.message_type = XInternAtom(n_display, "MANAGER", False);
  event.xclient.format = 32;
  event.xclient.data.l[0] = CurrentTime;
  event.xclient.data.l[1] = static_cast<long>(selection());
  event.xclient.data.l[2] = static_cast<long>(window_);
  XSendEvent(n_display, root, False, StructureNotifyMask, &event);
  XFlush(n_display);
}

}  // namespace nde
