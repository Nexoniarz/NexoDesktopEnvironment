// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "canvas.hpp"

#include <NTK/N_Image_Surface.H>
#include <NTK/N_Input.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <utility>

namespace nde {

namespace {

constexpr double kStep = 1.25;  // of the wheel
constexpr int kSlip = 3;        // pixels that a click may move

// The letters as the toolkit draws them, white on black.
std::shared_ptr<const Mask> letters(const std::string &text, int size) {
  constexpr int kRoom = 2, kMost = 8000;
  int w = 0, h = 0;
  {
    N_Image_Surface probe(1, 1);
    N_Surface_Device::push_current(&probe);
    n_font(NTK_HELVETICA_BOLD, size);
    w = std::clamp(static_cast<int>(std::ceil(n_width(text.c_str()))) + 2 * kRoom, 1, kMost);
    h = std::max(n_height(), 1);
    N_Surface_Device::pop_current();
  }
  N_Image_Surface surface(w, h);
  N_Surface_Device::push_current(&surface);
  n_rectf(0, 0, w, h, NTK_BLACK);
  n_font(NTK_HELVETICA_BOLD, size);
  n_color(NTK_WHITE);
  n_draw(text.c_str(), kRoom, h - n_descent());
  N_Surface_Device::pop_current();
  const std::unique_ptr<N_RGB_Image> image(surface.image());
  auto mask = std::make_shared<Mask>();
  if (!image || image->d() < 3) return mask;
  mask->w = image->data_w();
  mask->h = image->data_h();
  const int step = image->ld() ? image->ld() : mask->w * image->d();
  for (int y = 0; y < mask->h; ++y)
    for (int x = 0; x < mask->w; ++x) mask->cover.push_back(image->array[static_cast<std::ptrdiff_t>(y) * step + x * image->d() + 1]);  // green is the middle one
  return mask;
}

Area area_between(Point a, Point b) {
  const int left = static_cast<int>(std::floor(std::min(a.x, b.x))), top = static_cast<int>(std::floor(std::min(a.y, b.y)));
  return {left, top, static_cast<int>(std::ceil(std::max(a.x, b.x))) - left, static_cast<int>(std::ceil(std::max(a.y, b.y))) - top};
}

Shape::Kind kind_of(Tool tool) {
  switch (tool) {
    case Tool::Marker: return Shape::Kind::Marker;
    case Tool::Line: return Shape::Kind::Line;
    case Tool::Arrow: return Shape::Kind::Arrow;
    case Tool::Box: return Shape::Kind::Box;
    case Tool::Ellipse: return Shape::Kind::Ellipse;
    case Tool::Text: return Shape::Kind::Text;
    case Tool::Number: return Shape::Kind::Number;
    case Tool::Pixels: return Shape::Kind::Pixels;
    default: return Shape::Kind::Pen;
  }
}

}  // namespace

Canvas::Canvas(std::function<void()> changed) : N_Group(0, 0, 10, 10), changed_(std::move(changed)) {
  input_ = new N_Input(0, 0, 10, 10);
  input_->hide();
  input_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  input_->on([this] { finish_text(); });
  end();
  resizable(nullptr);
  show_picture({1, 1, {0, 0, 0}});
}

void Canvas::show_picture(Shot shot) {
  input_->hide();
  drawing_ = std::make_unique<Drawing>(std::move(shot));
  all_changed();
}

double Canvas::scale() const {
  N_Window *top = window();
  return Ntk::screen_scale(top ? top->screen_num() : 0);
}

void Canvas::all_changed() {
  draft_.reset();
  part_.reset();
  chosen_ = -1;
  view_.picture(drawing_->picture().w, drawing_->picture().h);
  update(drawing_->picture().area());
  changed_();
}

void Canvas::use(Tool tool) {
  finish_text();
  tool_ = tool;
  if (tool != Tool::Select) escape();
  if (N_Window *top = window(); top && top->shown()) top->cursor(tool == Tool::Select ? NTK_CURSOR_DEFAULT : NTK_CURSOR_CROSS);
  redraw();
}

void Canvas::pen(std::uint32_t rgb, std::size_t width) {
  rgb_ = rgb;
  width_ = std::min(width, kWidths.size() - 1);
  if (chosen_ < 0) return;
  Shape shape = drawing_->shapes()[static_cast<std::size_t>(chosen_)];
  shape.rgb = rgb_;
  if (!shape.letters) shape.width = kWidths[width_];
  drawing_->replace(static_cast<std::size_t>(chosen_), std::move(shape));
  update(drawing_->picture().area());
  changed_();
}

// --- seeing it ---------------------------------------------------------------------

void Canvas::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  view_.room(pw, ph);
  update(drawing_->picture().area());
}

void Canvas::zoom_by(double factor) {
  view_.zoom(factor, w() / 2.0, h() / 2.0);
  update(drawing_->picture().area());
  changed_();
}

void Canvas::fit() {
  view_.fit();
  update(drawing_->picture().area());
  changed_();
}

void Canvas::own_size() {
  view_.zoom_to(1 / scale());
  update(drawing_->picture().area());
  changed_();
}

void Canvas::update(const Area &part) {
  const double s = scale();
  const int wide = std::max(static_cast<int>(std::lround(w() * s)), 1), high = std::max(static_cast<int>(std::lround(h() * s)), 1);
  if (wide != buffer_w_ || high != buffer_h_) {
    buffer_w_ = wide;
    buffer_h_ = high;
    buffer_.assign(static_cast<std::size_t>(wide) * static_cast<std::size_t>(high) * 3, 0);
  }
  const Area all = drawing_->picture().area();
  if (part.w == all.w && part.h == all.h) {
    sample(0, 0, wide, high);
  } else if (!part.empty()) {
    const double z = view_.zoom() * s;
    const auto place = [&](double at, double start, int most) { return std::clamp(static_cast<int>(start * s + at * z), 0, most); };
    sample(place(part.x - 1, view_.left(), wide), place(part.y - 1, view_.top(), high),
           std::min(place(part.x + part.w + 1, view_.left(), wide) + 1, wide), std::min(place(part.y + part.h + 1, view_.top(), high) + 1, high));
  }
  redraw();
}

// The average of all pixels that come together in one, so that letters stay readable.
void Canvas::sample(int left, int top, int right, int bottom) {
  const Shot &picture = drawing_->picture();
  const double s = scale(), z = view_.zoom() * s;
  uchar ground[3];
  Ntk::get_color(N_Relief::color(RELIEF_WELL), ground[0], ground[1], ground[2]);
  struct Range {
    int from, to;
  };
  const auto range = [z, s](int at, double start, int most) -> Range {
    const double first = (at - start * s) / z, last = (at + 1 - start * s) / z;
    if (first + last < 0 || (first + last) / 2 >= most) return {0, 0};
    if (z >= 1) {
      const int one = std::clamp(static_cast<int>((first + last) / 2), 0, most - 1);
      return {one, one + 1};
    }
    const int from = std::clamp(static_cast<int>(std::lround(first)), 0, most - 1);
    return {from, std::clamp(static_cast<int>(std::lround(last)), from + 1, most)};
  };
  std::vector<Range> columns;
  for (int x = left; x < right; ++x) columns.push_back(range(x, view_.left(), picture.w));
  for (int y = top; y < bottom; ++y) {
    const Range rows = range(y, view_.top(), picture.h);
    unsigned char *to = buffer_.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(buffer_w_) + static_cast<std::size_t>(left)) * 3;
    for (const Range &column : columns) {
      const int count = (rows.to - rows.from) * (column.to - column.from);
      if (count == 0) {
        std::copy_n(ground, 3, to);
      } else {
        unsigned long sum[3]{};
        for (int py = rows.from; py < rows.to; ++py) {
          const unsigned char *from = picture.rgb.data() + (static_cast<std::size_t>(py) * static_cast<std::size_t>(picture.w) + static_cast<std::size_t>(column.from)) * 3;
          for (int px = column.from; px < column.to; ++px, from += 3)
            for (int i = 0; i < 3; ++i) sum[i] += from[i];
        }
        for (int i = 0; i < 3; ++i) to[i] = static_cast<unsigned char>(sum[i] / static_cast<unsigned long>(count));
      }
      to += 3;
    }
  }
}

void Canvas::frame(const Area &part) const {
  const double z = view_.zoom();
  const int left = x() + static_cast<int>(std::lround(view_.left() + part.x * z)), top = y() + static_cast<int>(std::lround(view_.top() + part.y * z));
  const int wide = std::max(static_cast<int>(std::lround(part.w * z)), 1), high = std::max(static_cast<int>(std::lround(part.h * z)), 1);
  // Two colours: one of them can be seen on every ground.
  n_color(NTK_BLACK);
  n_rect(left - 1, top - 1, wide + 2, high + 2);
  n_color(NTK_WHITE);
  n_line_style(NTK_DASH, 1);
  n_rect(left - 1, top - 1, wide + 2, high + 2);
  n_line_style(0);
}

void Canvas::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_push_clip(x(), y(), w(), h());
    N_RGB_Image image(buffer_.data(), buffer_w_, buffer_h_, 3);
    image.scale(w(), h(), 0, 1);
    image.draw(x(), y());
    if (part_) frame(*part_);
    if (draft_ && moves_) frame(nde::bounds(*draft_));
    else if (chosen_ >= 0) frame(nde::bounds(drawing_->shapes()[static_cast<std::size_t>(chosen_)]));
    n_pop_clip();
  }
  draw_children();
}

// --- drawing on it -------------------------------------------------------------------

Point Canvas::at_pointer() const {
  return {(Ntk::event_x() - x() - view_.left()) / view_.zoom(), (Ntk::event_y() - y() - view_.top()) / view_.zoom()};
}

Shape Canvas::new_shape(Point at) const {
  Shape shape{kind_of(tool_), rgb_, static_cast<double>(kWidths[width_]), {at}};
  if (tool_ != Tool::Pen && tool_ != Tool::Marker && tool_ != Tool::Number) shape.points.push_back(at);
  if (tool_ == Tool::Number) {
    const auto before = std::ranges::count(drawing_->shapes(), Shape::Kind::Number, &Shape::kind);
    shape.letters = letters(std::to_string(before + 1), kLetterSizes[width_]);
  }
  return shape;
}

void Canvas::press() {
  finish_text();
  from_ = last_ = at_pointer();
  if (tool_ == Tool::Text) return;  // where it is let go
  if (tool_ != Tool::Select) {
    draft_ = new_shape(from_);
    return update(drawing_->preview(&*draft_));
  }
  part_.reset();
  chosen_ = -1;
  const double reach = kSlip / view_.zoom();
  const auto &shapes = drawing_->shapes();
  for (std::size_t i = shapes.size(); i-- > 0 && chosen_ < 0;)  // the topmost first
    if (hits(shapes[i], from_, reach)) chosen_ = static_cast<int>(i);
  drags_part_ = chosen_ < 0;
  changed_();
  redraw();
}

void Canvas::drag() {
  const Point now = at_pointer();
  const double dx = now.x - last_.x, dy = now.y - last_.y;
  if (drags_part_) {
    const Area part = common(area_between(from_, now), drawing_->picture().area());
    if (part.w > kSlip && part.h > kSlip) part_ = part;
    else part_.reset();
    changed_();
    return redraw();
  }
  if (tool_ == Tool::Select && chosen_ >= 0 && !moves_) {
    if (std::hypot(now.x - from_.x, now.y - from_.y) * view_.zoom() < kSlip) return;
    moves_ = true;
    draft_ = drawing_->shapes()[static_cast<std::size_t>(chosen_)];
    drawing_->lift(chosen_);
    update(drawing_->picture().area());
  }
  if (!draft_) return;
  if (moves_ || draft_->kind == Shape::Kind::Number) {
    for (Point &p : draft_->points) p = {p.x + dx, p.y + dy};
  } else if (draft_->kind == Shape::Kind::Pen || draft_->kind == Shape::Kind::Marker) {
    draft_->points.push_back(now);
  } else {
    draft_->points.back() = now;
    if (Ntk::event_shift()) {  // straight lines, squares and circles
      const double wide = now.x - from_.x, high = now.y - from_.y;
      const bool is_line = draft_->kind == Shape::Kind::Line || draft_->kind == Shape::Kind::Arrow;
      if (is_line && std::abs(wide) > 2 * std::abs(high)) draft_->points.back().y = from_.y;
      else if (is_line && std::abs(high) > 2 * std::abs(wide)) draft_->points.back().x = from_.x;
      else draft_->points.back() = {from_.x + std::copysign(std::abs(high), wide), now.y};
    }
  }
  last_ = now;
  update(drawing_->preview(&*draft_));
}

void Canvas::release() {
  const Point now = at_pointer();
  drags_part_ = false;
  if (tool_ == Tool::Text) return begin_text(now);
  if (!draft_) return;
  Shape shape = std::move(*draft_);
  draft_.reset();
  if (std::exchange(moves_, false)) {
    drawing_->replace(static_cast<std::size_t>(chosen_), std::move(shape));
  } else {
    // A click with one of these is a slip; with a pen it is a dot, and a number is placed so.
    const bool needs_size = shape.points.size() == 2 && shape.kind != Shape::Kind::Pen && shape.kind != Shape::Kind::Marker;
    if (needs_size && std::hypot(now.x - from_.x, now.y - from_.y) < kSlip) return update(drawing_->preview(nullptr));
    drawing_->add(std::move(shape));
  }
  update(drawing_->picture().area());
  changed_();
}

void Canvas::begin_text(Point at) {
  constexpr int kLeastWidth = 120, kPad = 6, kMostSize = 60;
  text_at_ = at;
  const int size = std::clamp(static_cast<int>(kLetterSizes[width_] * view_.zoom()), 10, kMostSize);
  const int high = size + 2 * kPad;
  const int left = std::clamp(Ntk::event_x(), x(), std::max(x() + w() - kLeastWidth, x()));
  const int top = std::clamp(Ntk::event_y(), y(), std::max(y() + h() - high, y()));
  input_->textfont(NTK_HELVETICA_BOLD);
  input_->textsize(size);
  input_->value("");
  input_->resize(left, top, x() + w() - left, high);
  input_->show();
  input_->take_focus();
  redraw();
}

void Canvas::finish_text() {
  if (!input_->visible()) return;
  const std::string text = input_->value();
  input_->hide();
  take_focus();
  redraw();
  if (text.find_first_not_of(' ') == std::string::npos) return;
  drawing_->add({Shape::Kind::Text, rgb_, static_cast<double>(kWidths[width_]), {text_at_}, letters(text, kLetterSizes[width_])});
  update(drawing_->picture().area());
  changed_();
}

void Canvas::choose_all() {
  finish_text();
  chosen_ = -1;
  part_ = drawing_->picture().area();
  changed_();
  redraw();
}

void Canvas::crop() {
  if (!part_) return;
  drawing_->crop(*part_);
  all_changed();
}

void Canvas::remove_chosen() {
  if (chosen_ < 0) return;
  drawing_->remove(static_cast<std::size_t>(std::exchange(chosen_, -1)));
  update(drawing_->picture().area());
  changed_();
}

bool Canvas::escape() {
  const bool writes = input_->visible() != 0, any = writes || draft_ || part_ || chosen_ >= 0;
  if (!any) return false;
  if (writes) {
    input_->hide();
    take_focus();
  }
  draft_.reset();
  moves_ = drags_part_ = false;
  part_.reset();
  chosen_ = -1;
  drawing_->lift(-1);
  drawing_->preview(nullptr);
  update(drawing_->picture().area());
  changed_();
  return true;
}

void Canvas::undo() {
  escape();
  drawing_->undo();
  all_changed();
}

void Canvas::redo() {
  escape();
  drawing_->redo();
  all_changed();
}

void Canvas::turn() {
  finish_text();
  drawing_->turn();
  all_changed();
}

int Canvas::handle(int event) {
  switch (event) {
    case NTK_FOCUS: case NTK_UNFOCUS: return 1;
    case NTK_ENTER: case NTK_MOVE: return 1;
    case NTK_PUSH:
      if (input_->visible() && Ntk::event_inside(input_)) break;
      take_focus();
      drags_view_ = Ntk::event_button() == NTK_MIDDLE_MOUSE;
      if (drags_view_) last_ = {static_cast<double>(Ntk::event_x()), static_cast<double>(Ntk::event_y())};
      else if (Ntk::event_button() == NTK_LEFT_MOUSE) press();
      return 1;
    case NTK_DRAG:
      if (drags_view_) {
        view_.drag(Ntk::event_x() - last_.x, Ntk::event_y() - last_.y);
        last_ = {static_cast<double>(Ntk::event_x()), static_cast<double>(Ntk::event_y())};
        update(drawing_->picture().area());
      } else if (Ntk::event_state(NTK_BUTTON1)) {
        drag();
      }
      return 1;
    case NTK_RELEASE:
      if (!std::exchange(drags_view_, false) && Ntk::event_button() == NTK_LEFT_MOUSE) release();
      return 1;
    case NTK_MOUSEWHEEL:
      if (Ntk::event_dy() == 0 || draft_ || input_->visible()) return 0;
      view_.zoom(Ntk::event_dy() < 0 ? kStep : 1 / kStep, Ntk::event_x() - x(), Ntk::event_y() - y());
      update(drawing_->picture().area());
      changed_();
      return 1;
    default: break;
  }
  return N_Group::handle(event);
}

}  // namespace nde
