// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Files on the clipboard, as other file managers have them: the toolkit's own
// clipboard knows only texts and pictures. With a connection of its own.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "x11.hpp"

namespace nexo {

class FileClipboard {
 public:
  using Files = std::vector<std::filesystem::path>;

  FileClipboard();
  ~FileClipboard();
  FileClipboard(const FileClipboard &) = delete;
  FileClipboard &operator=(const FileClipboard &) = delete;

  void put(Files files, bool cut);
  // `done` gets what is there, whoever has put it; not at all if nobody answers.
  void take(std::function<void(const Files &files, bool cut)> done);
  void clear();  // what was cut has been moved: it can't be moved twice

 private:
  static void on_readable(int fd, void *self);
  void read_events();
  void answer(const xcb_selection_request_event_t &request);
  void received(const xcb_selection_notify_event_t &event);
  void ask(xcb_atom_t target);
  std::string text_of(xcb_atom_t target) const;

  nde::X11 x_;
  xcb_window_t window_ = XCB_WINDOW_NONE;
  xcb_atom_t clipboard_, targets_, files_target_, list_target_, cut_target_, text_target_, property_;
  bool ours_ = false, cut_ = false;
  Files ours_files_;
  std::function<void(const Files &, bool)> done_;  // while a question is open
  Files got_;
};

}  // namespace nexo
