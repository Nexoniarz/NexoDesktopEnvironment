// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screensaver on all monitors, in windows of its own or inside of the locked screen.
#pragma once

#include <memory>
#include <vector>

#include "saver_list.hpp"

class N_Window;

namespace nde {

class SaverWindow;

class Savers {
 public:
  Savers();
  ~Savers();  // hides them
  Savers(const Savers &) = delete;
  Savers &operator=(const Savers &) = delete;

  // `inside`: a window that is shown and covers all monitors; without one they are
  // windows that the window manager has no say in.
  void show(const Saver &saver, const std::filesystem::path &pictures, N_Window *inside);
  void hide();
  bool shown() const { return !windows_.empty(); }
  N_Window *first() const;
  // Whether this event, that the toolkit has now, is somebody who is back.
  bool is_somebody(int event);

 private:
  std::vector<std::unique_ptr<SaverWindow>> windows_;
  bool moved_ = false;
  int from_x_ = 0, from_y_ = 0;  // where the pointer was first
};

}  // namespace nde
