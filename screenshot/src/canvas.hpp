// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The picture in the window, and drawing on it.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "drawing.hpp"
#include "tools.hpp"
#include "view.hpp"

class N_Input;

namespace nde {

class Canvas : public N_Group {
 public:
  // `changed`: the drawing, what is chosen, or how large it is seen. `picked`: a colour was taken from the picture.
  Canvas(std::function<void()> changed, std::function<void(std::uint32_t rgb)> picked);

  void show_picture(Shot shot);
  Drawing &drawing() { return *drawing_; }
  void use(Tool tool);
  Tool tool() const { return tool_; }
  void pen(std::uint32_t rgb, std::size_t width);  // also for what is chosen
  void fill(bool filled);                          // the same

  // The part that is chosen, in pixels of the picture.
  const std::optional<Area> &part() const { return part_; }
  void choose_all();
  bool has_chosen() const { return part_ || chosen_ >= 0; }
  void crop();
  void remove_chosen();
  bool escape();       // from what is being done; false if there is nothing
  void finish_text();  // what is written becomes a part of the picture

  void undo();
  void redo();
  // Changes of the picture as a whole.
  void turn(int quarters);
  void mirror(bool across);
  void resize_picture(int w, int h);
  // Changes of the chosen part, or of all: only to see them, and then for good.
  using Change = std::function<void(Shot &shot, const Area &area)>;
  void try_change(const Change &change);  // empty: as it was
  void change(const Change &change);
  double zoom() const { return view_.zoom() * scale(); }  // 1: a pixel is a pixel of the screen
  void zoom_by(double factor);
  void fit();
  void own_size();

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  double scale() const;
  Point at_pointer() const;
  Shape new_shape(Point at) const;
  void press();
  void drag();
  void release();
  void begin_text(Point at);
  void edit_text(int index);
  void nudge(int dx, int dy);
  void pick(Point at);
  int grip_at(Point at) const;  // of what is chosen; -1 for none
  void draw_grips(const Shape &shape) const;
  void update(const Area &part);  // of the picture
  void all_changed();             // also its size
  void sample(int left, int top, int right, int bottom);
  void frame(const Area &part) const;

  std::function<void()> changed_;
  std::function<void(std::uint32_t)> picked_;
  std::unique_ptr<Drawing> drawing_;
  nexo::View view_;
  Tool tool_ = Tool::Select;
  std::uint32_t rgb_ = kColours[0];
  std::size_t width_ = 1;
  bool filled_ = false;

  std::optional<Shape> draft_;
  std::optional<Area> part_;
  int chosen_ = -1;  // of the shapes
  Point from_, last_;
  bool drags_view_ = false, drags_part_ = false, moves_ = false;
  int grip_ = -1;     // that is being pulled
  int writes_ = -1;   // the text that is written anew
  N_Input *input_;
  Point text_at_;

  int buffer_w_ = 0, buffer_h_ = 0;
  std::vector<unsigned char> buffer_;  // the window's pixels
};

}  // namespace nde
