// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "clipboard.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/Xatom.h>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace nde {

namespace {

constexpr int kLongs = 32, kBytes = 8;  // the formats of properties
constexpr std::size_t kMostTransfers = 32;

const unsigned char *bytes(const void *data) { return static_cast<const unsigned char *>(data); }

std::size_t piece() {  // a quarter of the largest request, as ICCCM recommends
  const long words = XExtendedMaxRequestSize(n_display) ? XExtendedMaxRequestSize(n_display) : XMaxRequestSize(n_display);
  constexpr std::size_t kMost = std::size_t{4} << 20;
  return std::min(static_cast<std::size_t>(words), kMost);  // it is in units of four bytes
}

// The other program may end at any time; that must not end us.
class ErrorsAside {
 public:
  ErrorsAside() {
    XSync(n_display, False);
    before_ = XSetErrorHandler([](Display *, XErrorEvent *) { return 0; });
  }
  ~ErrorsAside() {
    XSync(n_display, False);
    XSetErrorHandler(before_);
  }
  ErrorsAside(const ErrorsAside &) = delete;
  ErrorsAside &operator=(const ErrorsAside &) = delete;

 private:
  XErrorHandler before_;
};

}  // namespace

PictureClipboard::PictureClipboard(std::string png, std::function<void()> lost)
    : png_(std::move(png)),
      lost_(std::move(lost)),
      window_(XCreateSimpleWindow(n_display, RootWindow(n_display, n_screen), -1, -1, 1, 1, 0, 0, 0)),
      clipboard_(XInternAtom(n_display, "CLIPBOARD", False)),
      targets_(XInternAtom(n_display, "TARGETS", False)),
      picture_(XInternAtom(n_display, "image/png", False)),
      timestamp_(XInternAtom(n_display, "TIMESTAMP", False)),
      multiple_(XInternAtom(n_display, "MULTIPLE", False)),
      pair_(XInternAtom(n_display, "ATOM_PAIR", False)),
      pieces_(XInternAtom(n_display, "INCR", False)) {
  since_ = server_time();
  Ntk::add_system_handler(on_event, this);
  XSetSelectionOwner(n_display, clipboard_, window_, since_);
  ours_ = XGetSelectionOwner(n_display, clipboard_) == window_;
}

PictureClipboard::~PictureClipboard() {
  Ntk::remove_system_handler(on_event);
  XDestroyWindow(n_display, window_);
}

// Of the X server: programs that keep the clipboard ask since when it is ours.
Time PictureClipboard::server_time() const {
  XSelectInput(n_display, window_, PropertyChangeMask);
  XChangeProperty(n_display, window_, timestamp_, XA_INTEGER, kLongs, PropModeAppend, nullptr, 0);
  XEvent event;
  XWindowEvent(n_display, window_, PropertyChangeMask, &event);
  return event.xproperty.time;
}

int PictureClipboard::on_event(void *event, void *data) {
  auto *self = static_cast<PictureClipboard *>(data);
  const auto *x = static_cast<const XEvent *>(event);
  if (x->type == PropertyNotify && x->xproperty.state == PropertyDelete && x->xproperty.window != self->window_) {
    self->send_next(x->xproperty.window, x->xproperty.atom);
    return 0;
  }
  if (x->xany.window != self->window_) return 0;
  if (x->type == SelectionRequest) self->answer(x->xselectionrequest);
  if (x->type == SelectionClear && x->xselectionclear.selection == self->clipboard_) {
    self->ours_ = false;
    self->lost_();
  }
  return 1;
}

bool PictureClipboard::give(Window to, Atom target, Atom property) {
  if (target == targets_) {
    const std::array<Atom, 4> known{targets_, timestamp_, multiple_, picture_};
    XChangeProperty(n_display, to, property, XA_ATOM, kLongs, PropModeReplace, bytes(known.data()), static_cast<int>(known.size()));
    return true;
  }
  if (target == timestamp_) {
    const long since = static_cast<long>(since_);
    XChangeProperty(n_display, to, property, XA_INTEGER, kLongs, PropModeReplace, bytes(&since), 1);
    return true;
  }
  if (target != picture_) return false;
  if (png_.size() <= piece()) {
    XChangeProperty(n_display, to, property, picture_, kBytes, PropModeReplace, bytes(png_.data()), static_cast<int>(png_.size()));
    return true;
  }
  if (transfers_.size() >= kMostTransfers) transfers_.erase(transfers_.begin());  // it has long given up
  XSelectInput(n_display, to, PropertyChangeMask);
  const long size = static_cast<long>(png_.size());
  XChangeProperty(n_display, to, property, pieces_, kLongs, PropModeReplace, bytes(&size), 1);
  transfers_.push_back({to, property, picture_});
  return true;
}

void PictureClipboard::send_next(Window to, Atom property) {
  const auto it = std::ranges::find_if(transfers_, [&](const Transfer &t) { return t.to == to && t.property == property; });
  if (it == transfers_.end()) return;
  const ErrorsAside aside;
  const std::size_t count = std::min(piece(), png_.size() - it->sent);  // an empty piece is the end
  XChangeProperty(n_display, to, property, it->type, kBytes, PropModeReplace, bytes(png_.data() + it->sent), static_cast<int>(count));
  it->sent += count;
  if (count > 0) return;
  transfers_.erase(it);
  if (std::ranges::find(transfers_, to, &Transfer::to) == transfers_.end()) XSelectInput(n_display, to, NoEventMask);
}

void PictureClipboard::answer(const XSelectionRequestEvent &request) {
  XEvent reply{};
  reply.xselection.type = SelectionNotify;
  reply.xselection.requestor = request.requestor;
  reply.xselection.selection = request.selection;
  reply.xselection.target = request.target;
  reply.xselection.time = request.time;
  reply.xselection.property = None;  // "not that"
  // Old programs leave the property out.
  const Atom property = request.property == None ? request.target : request.property;
  const ErrorsAside aside;
  if (request.target != multiple_) {
    if (give(request.requestor, request.target, property)) reply.xselection.property = property;
  } else if (request.property != None) {  // pairs of targets and properties, all at once
    constexpr long kMostWords = 64;
    Atom type = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char *data = nullptr;
    XGetWindowProperty(n_display, request.requestor, property, 0, kMostWords, False, pair_, &type, &format, &count, &left, &data);
    const std::unique_ptr<unsigned char, int (*)(void *)> owner(data, XFree);
    if (data && type == pair_ && format == kLongs) {
      auto *pairs = reinterpret_cast<Atom *>(data);  // Xlib aligns it for longs, which atoms are there
      for (unsigned long i = 0; i + 1 < count; i += 2)
        if (pairs[i] == multiple_ || !give(request.requestor, pairs[i], pairs[i + 1])) pairs[i + 1] = None;
      XChangeProperty(n_display, request.requestor, property, pair_, kLongs, PropModeReplace, data, static_cast<int>(count));
      reply.xselection.property = property;
    }
  }
  XSendEvent(n_display, request.requestor, False, NoEventMask, &reply);
}

}  // namespace nde
