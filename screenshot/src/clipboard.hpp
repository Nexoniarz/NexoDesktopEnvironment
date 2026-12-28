// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A PNG picture on the clipboard, for as long as nothing else is copied. X11
// keeps no copy: the program that has it answers those who want to paste it.
#pragma once

#include <X11/Xlib.h>

#include <functional>
#include <string>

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
  static int on_event(void *event, void *self);
  void answer(const XSelectionRequestEvent &request) const;

  const std::string png_;
  std::function<void()> lost_;
  Window window_ = 0;
  Atom clipboard_, targets_, picture_;
  bool ours_ = false;
};

}  // namespace nde
