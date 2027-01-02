// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A PNG picture on the clipboard, for as long as nothing else is copied. X11
// keeps no copy: the program that has it answers those who want to paste it.
#pragma once

#include <X11/Xlib.h>

#include <functional>
#include <string>
#include <vector>

namespace nde {

class PictureClipboard {
 public:
  // `lost` comes when another program has copied something.
  PictureClipboard(std::string png, std::function<void()> lost);
  ~PictureClipboard();
  PictureClipboard(const PictureClipboard &) = delete;
  PictureClipboard &operator=(const PictureClipboard &) = delete;

  bool ours() const { return ours_; }

 private:
  // A large picture goes in pieces: the next one when the last one was taken (INCR).
  struct Transfer {
    Window to = 0;
    Atom property = None, type = None;
    std::size_t sent = 0;
  };
  static int on_event(void *event, void *self);
  Time server_time() const;
  void answer(const XSelectionRequestEvent &request);
  bool give(Window to, Atom target, Atom property);
  void send_next(Window to, Atom property);

  const std::string png_;
  std::function<void()> lost_;
  Window window_ = 0;
  Atom clipboard_, targets_, picture_, timestamp_, multiple_, pair_, pieces_;
  Time since_ = CurrentTime;
  std::vector<Transfer> transfers_;
  bool ours_ = false;
};

}  // namespace nde
