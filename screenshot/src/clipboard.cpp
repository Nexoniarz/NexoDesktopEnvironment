// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "clipboard.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/Xatom.h>

#include <array>
#include <cstdio>
#include <utility>

namespace nde {

PictureClipboard::PictureClipboard(std::string png, std::function<void()> lost)
    : png_(std::move(png)),
      lost_(std::move(lost)),
      window_(XCreateSimpleWindow(n_display, RootWindow(n_display, n_screen), -1, -1, 1, 1, 0, 0, 0)),
      clipboard_(XInternAtom(n_display, "CLIPBOARD", False)),
      targets_(XInternAtom(n_display, "TARGETS", False)),
      picture_(XInternAtom(n_display, "image/png", False)) {
  Ntk::add_system_handler(on_event, this);
  XSetSelectionOwner(n_display, clipboard_, window_, CurrentTime);
  ours_ = XGetSelectionOwner(n_display, clipboard_) == window_;
}

PictureClipboard::~PictureClipboard() {
  Ntk::remove_system_handler(on_event);
  XDestroyWindow(n_display, window_);
}

int PictureClipboard::on_event(void *event, void *data) {
  auto *self = static_cast<PictureClipboard *>(data);
  const auto *x = static_cast<const XEvent *>(event);
  if (x->xany.window != self->window_) return 0;
  if (x->type == SelectionRequest) self->answer(x->xselectionrequest);
  if (x->type == SelectionClear && x->xselectionclear.selection == self->clipboard_) {
    self->ours_ = false;
    self->lost_();
  }
  return 1;
}

void PictureClipboard::answer(const XSelectionRequestEvent &request) const {
  XEvent reply{};
  reply.xselection.type = SelectionNotify;
  reply.xselection.requestor = request.requestor;
  reply.xselection.selection = request.selection;
  reply.xselection.target = request.target;
  reply.xselection.time = request.time;
  reply.xselection.property = None;  // "not that"
  // Old programs leave the property out.
  const Atom property = request.property == None ? request.target : request.property;
  // The other program may have ended meanwhile; that must not end us.
  XSync(n_display, False);
  const XErrorHandler before = XSetErrorHandler([](Display *, XErrorEvent *) { return 0; });
  constexpr long kHead = 64;  // of a request, more than enough
  const long longest = (XExtendedMaxRequestSize(n_display) ? XExtendedMaxRequestSize(n_display) : XMaxRequestSize(n_display)) * 4 - kHead;
  if (request.target == targets_) {
    const std::array<Atom, 2> known{targets_, picture_};
    XChangeProperty(n_display, request.requestor, property, XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char *>(known.data()),
                    static_cast<int>(known.size()));
    reply.xselection.property = property;
  } else if (request.target == picture_ && static_cast<long>(png_.size()) <= longest) {
    XChangeProperty(n_display, request.requestor, property, picture_, 8, PropModeReplace, reinterpret_cast<const unsigned char *>(png_.data()),
                    static_cast<int>(png_.size()));
    reply.xselection.property = property;
  } else if (request.target == picture_) {
    std::fputs("nexo-screenshot: the picture is too large for the clipboard\n", stderr);
  }
  XSendEvent(n_display, request.requestor, False, NoEventMask, &reply);
  XSync(n_display, False);
  XSetErrorHandler(before);
}

}  // namespace nde
