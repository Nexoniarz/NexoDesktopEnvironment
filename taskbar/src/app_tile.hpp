// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A program on the start screen, as a tile or as a line in a list.
#pragma once

#include <NTK/N_Button.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "apps.hpp"
#include "backdrop.hpp"
#include "colours.hpp"
#include "tasks.hpp"

namespace nde {

constexpr int kTileUnit = 78, kTileGap = 8;  // a small tile with the gap after it

// What a tile shows besides its name and icon.
struct LiveText {
  std::string title, text;
  N_Image *icon = nullptr;  // instead of its own; kept by find_icon()
  int count = 0;            // of new things; 0: nothing to count
  bool large = false;       // the title is a number, such as a day
  bool operator==(const LiveText &) const = default;
};

class AppTile : public N_Button {
 public:
  AppTile(const App &app, bool line, const Backdrop &behind);

  void hue(Hue hue);
  void icon_size(int size);
  void resize(int x, int y, int w, int h) override;
  // Shows this on all of the tile instead of its icon, as much of the middle as fits.
  void picture(const IconPixels &whole, double scale);

  // Nothing takes it back to the icon. Small tiles have no room for it.
  void live(const std::optional<LiveText> &what);

  // While the tiles are being changed: signs to remove this one and to give it another size.
  enum class Sign { Nowhere, Remove, Resize };
  void editing(bool on);
  Sign sign_at(int px, int py) const;
  void lifted(bool on);  // above the others, which are seen around its corners

  const std::string id;
  int goal_x = 0, goal_y = 0;  // where it belongs when the board isn't scrolled
  std::function<void(AppTile &)> focused;
  // Gets the mouse first; true if that was all.
  std::function<bool(AppTile &, int event)> edited;

  int handle(int event) override;

 protected:
  void draw() override;

 private:
  void draw_picture(int sink) const;
  void draw_signs() const;
  void draw_live(int sink) const;
  int text_height() const;
  int sign_side() const;
  int sign_edge() const;
  int sign_x() const;
  int remove_y() const;
  int resize_y() const;

  void tell();  // in a tooltip what there is no room for

  const std::string name_, comment_, icon_name_;
  std::unique_ptr<N_RGB_Image> picture_;
  const bool line_;
  bool editing_ = false, lifted_ = false;
  const Backdrop &behind_;
  N_Color text_ = N_Relief::color(RELIEF_TEXT);
  N_Image *icon_ = nullptr;  // kept by find_icon()
  int size_ = 0;
  std::optional<LiveText> live_;
};

}  // namespace nde
