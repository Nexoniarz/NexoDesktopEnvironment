// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A picture and what was drawn on it, which can be taken back. Without the toolkit.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "shot.hpp"

namespace nde {

struct Point {
  double x = 0, y = 0;
};

// How much of each pixel is covered, as of letters.
struct Mask {
  int w = 0, h = 0;
  std::vector<unsigned char> cover;
};

// In the pixels of the picture.
struct Shape {
  enum class Kind { Pen, Marker, Line, Arrow, Box, Ellipse, Text, Number, Pixels, Blur };
  Kind kind = Kind::Pen;
  std::uint32_t rgb = 0;
  double width = 4;
  // Of a pen and marker the way; of the others two corners or ends; of a text its upper left corner, of a number its middle.
  std::vector<Point> points;
  std::shared_ptr<const Mask> letters{};  // of a text or number
  std::string text{};   // that the letters are of, as long as they can be written anew
  bool filled = false;  // a box or ellipse
};

Area bounds(const Shape &shape);                          // all pixels that it can change
bool hits(const Shape &shape, Point at, double reach);    // whether a click there means it
void paint(const Shape &shape, Shot &onto, const Area &only);

// Where one takes a shape to change its size: the ends of a line, or the corners of a box. Others have none.
std::vector<Point> grips(const Shape &shape);
void pull(Shape &shape, std::size_t grip, Point to);

class Drawing {
 public:
  explicit Drawing(Shot shot);

  const Shot &picture() const { return shown_; }  // with everything on it
  const std::vector<Shape> &shapes() const { return now_.shapes; }

  // One that is still being drawn, or none. What has changed since the last time.
  Area preview(const Shape *shape);
  // Takes this one off for as long as it is moved; -1: all are back.
  void lift(int index);

  void add(Shape shape);
  void replace(std::size_t index, Shape shape);
  void remove(std::size_t index);
  // All of these also move the shapes, which can still be changed then.
  void crop(const Area &area);  // nothing happens if there is nothing in it
  void turn(int quarters = 1);  // to the right
  void mirror(bool across);     // left and right; else top and bottom. Letters stay readable
  void resize(int w, int h);

  // The picture below the shapes.
  const Shot &base() const { return *now_.base; }
  void change_base(Shot base);           // of the same size
  void try_base(std::optional<Shot> base);  // only shows it, until the next step or nothing

  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }
  void undo();
  void redo();
  // Every state has a number of its own, to know whether this one was saved.
  std::uint64_t state() const { return now_.number; }

 private:
  struct State {
    std::shared_ptr<const Shot> base;
    std::vector<Shape> shapes;
    std::uint64_t number = 0;
  };
  void step(State next);
  void rebuild();

  State now_;
  std::optional<Shot> tried_;
  std::vector<State> undo_, redo_;
  std::uint64_t last_number_ = 0;
  int lifted_ = -1;
  Shot done_, shown_;  // without and with the preview
  Area drawn_;         // where that is
};

}  // namespace nde
