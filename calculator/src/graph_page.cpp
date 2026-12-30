// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "colours.hpp"
#include "i18n.hpp"
#include "pages.hpp"

namespace nexo {

namespace {

constexpr std::array<nde::Hue, GraphPage::kCurves> kHues{nde::Hue::Blue, nde::Hue::Orange, nde::Hue::Green, nde::Hue::Violet};
constexpr double kFirstScale = 1.0 / 40;  // of a pixel: 40 for a whole

N_Color colour_of(nde::Hue hue) { return static_cast<N_Color>(nde::info(hue).rgb << 8); }

std::string number_text(double value) {
  std::array<char, 32> text{};
  std::snprintf(text.data(), text.size(), "%.6g", value);
  return text.data();
}

// 1, 2 or 5 times a power of ten, so that lines are at least this far apart.
double step_for(double least) {
  constexpr double kTen = 10, kTwo = 2, kFive = 5;
  const double power = std::pow(kTen, std::floor(std::log10(least)));
  for (const double by : {1.0, kTwo, kFive})
    if (power * by >= least) return power * by;
  return power * kTen;
}

}  // namespace

class GraphPage::Plot : public N_Widget {
 public:
  explicit Plot(const GraphPage &page) : N_Widget(0, 0, 10, 10), page_(page) {}

  void home() {
    middle_x_ = middle_y_ = 0;
    scale_ = kFirstScale;
    redraw();
  }

  int handle(int event) override {
    switch (event) {
      case NTK_ENTER: case NTK_LEAVE: case NTK_MOVE: redraw(); return 1;
      case NTK_PUSH:
        if (Ntk::event_clicks() > 0) home();
        last_x_ = Ntk::event_x(), last_y_ = Ntk::event_y();
        return 1;
      case NTK_DRAG:
        move((last_x_ - Ntk::event_x()) * scale_, (Ntk::event_y() - last_y_) * scale_);
        last_x_ = Ntk::event_x(), last_y_ = Ntk::event_y();
        return 1;
      case NTK_RELEASE: return 1;
      case NTK_MOUSEWHEEL: {
        constexpr double kStep = 1.2;
        zoom(std::pow(kStep, Ntk::event_dy()), Ntk::event_x(), Ntk::event_y());
        return 1;
      }
      default: return N_Widget::handle(event);
    }
  }

 protected:
  void draw() override {
    n_push_clip(x(), y(), w(), h());
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_WELL));
    draw_grid();
    for (std::size_t i = 0; i < kCurves; ++i)
      if (page_.curves_[i]) draw_curve(*page_.curves_[i], colour_of(kHues[i]));
    if (Ntk::belowmouse() == this) draw_reading();
    n_pop_clip();
  }

 private:
  static constexpr double kFarthest = 1e12, kLeastScale = 1e-9, kMostScale = 1e9;

  double x_at(double pixel) const { return middle_x_ + (pixel - x() - w() / 2.0) * scale_; }
  double pixel_x(double value) const { return x() + w() / 2.0 + (value - middle_x_) / scale_; }
  double pixel_y(double value) const { return y() + h() / 2.0 - (value - middle_y_) / scale_; }

  void move(double by_x, double by_y) {
    middle_x_ = std::clamp(middle_x_ + by_x, -kFarthest, kFarthest);
    middle_y_ = std::clamp(middle_y_ + by_y, -kFarthest, kFarthest);
    redraw();
  }

  // What is under the pointer stays there.
  void zoom(double by, int at_x, int at_y) {
    // Farther out the numbers would have no digits left for the pixels.
    const double least = std::max(kLeastScale, std::max(std::abs(middle_x_), std::abs(middle_y_)) * 1e-13);
    const double next = std::clamp(scale_ * by, least, kMostScale);
    const double from_x = at_x - x() - w() / 2.0, from_y = y() + h() / 2.0 - at_y;
    const double before = scale_;
    scale_ = next;
    move(from_x * (before - next), from_y * (before - next));
  }

  void draw_grid() const {
    constexpr int kApart = 60, kText = 60, kLineHeight = 16;
    const double step = step_for(kApart * scale_);
    const N_Color line = N_Relief::color(RELIEF_LINE), axis = N_Relief::color(RELIEF_TEXT_MUTED);
    // The axes' numbers stay in sight when the axes don't.
    const int axis_x = static_cast<int>(std::clamp(pixel_x(0), x() + 0.0, x() + w() - 1.0));
    const int axis_y = static_cast<int>(std::clamp(pixel_y(0), y() + 0.0, y() + h() - 1.0));
    const double left = std::ceil(x_at(x()) / step), low = std::ceil((middle_y_ - h() / 2.0 * scale_) / step);
    const int across = static_cast<int>(w() * scale_ / step) + 1, down = static_cast<int>(h() * scale_ / step) + 1;
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    for (int i = 0; i <= across; ++i) {
      const double value = (left + i) * step;
      const int at = static_cast<int>(pixel_x(value));
      n_rectf(at, y(), 1, h(), line);
      if (left + i == 0) continue;
      n_color(axis);
      const int top = std::min(axis_y + 2, y() + h() - kLineHeight);
      n_draw(number_text(value).c_str(), at - kText / 2, top, kText, kLineHeight, NTK_ALIGN_CENTER, nullptr, 0);
    }
    for (int i = 0; i <= down; ++i) {
      const double value = (low + i) * step;
      const int at = static_cast<int>(pixel_y(value));
      n_rectf(x(), at, w(), 1, line);
      if (low + i == 0) continue;
      n_color(axis);
      const bool inside = axis_x + kText + 4 < x() + w();
      n_draw(number_text(value).c_str(), inside ? axis_x + 4 : axis_x - kText - 4, at - kLineHeight / 2, kText, kLineHeight,
             (inside ? NTK_ALIGN_LEFT : NTK_ALIGN_RIGHT) | NTK_ALIGN_INSIDE, nullptr, 0);
    }
    n_rectf(static_cast<int>(pixel_x(0)), y(), 1, h(), axis);
    n_rectf(x(), static_cast<int>(pixel_y(0)), w(), 1, axis);
  }

  void draw_curve(const Expression &curve, N_Color colour) const {
    n_color(colour);
    n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, 2);
    // Far outside a line is as good at the edge, and X11 has 16 bits.
    const double above = y() - 2.0 * h(), below = y() + 3.0 * h();
    bool drawing = false;
    double before = 0;
    const auto stop = [&drawing] {
      if (drawing) n_end_line();
      drawing = false;
    };
    constexpr double kPart = 0.5;  // of a pixel
    for (double at = x() - 1; at <= x() + w() + 1; at += kPart) {
      const double value = curve.at(x_at(at), Angle::Radians);
      if (!std::isfinite(value)) {
        stop();
        continue;
      }
      const double pixel = std::clamp(pixel_y(value), above, below);
      // From above the window to below it within half a pixel: a pole, as of 1/x, not a line.
      if (drawing && std::abs(pixel - before) > 2.0 * h()) stop();
      if (!drawing) n_begin_line();
      drawing = true;
      n_vertex(at, pixel);
      before = pixel;
    }
    stop();
    n_line_style(0);
  }

  // The values under the pointer.
  void draw_reading() const {
    constexpr int kWidth = 170, kRow = 20, kInset = 8, kDot = 4;
    const int at = Ntk::event_x();
    const double value = x_at(at);
    std::vector<std::pair<std::string, N_Color>> lines{{"x = " + number_text(value), N_Relief::color(RELIEF_TEXT)}};
    n_rectf(at, y(), 1, h(), N_Relief::color(RELIEF_TEXT_MUTED));
    for (std::size_t i = 0; i < kCurves; ++i) {
      if (!page_.curves_[i]) continue;
      const double found = page_.curves_[i]->at(value, Angle::Radians);
      lines.emplace_back(std::isfinite(found) ? "y = " + number_text(found) : "–", colour_of(kHues[i]));
      const double pixel = pixel_y(found);
      if (std::isfinite(found) && pixel >= y() && pixel <= y() + h())
        N_Theme::fill_rounded(at - kDot, static_cast<int>(pixel) - kDot, 2 * kDot + 1, 2 * kDot + 1, kDot, colour_of(kHues[i]));
    }
    const int height = static_cast<int>(lines.size()) * kRow + kInset;
    const int left = at < x() + w() / 2 ? x() + w() - kWidth - kInset : x() + kInset;  // not under the pointer
    N_Theme::fill_rounded(left, y() + kInset, kWidth, height, N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::color(RELIEF_KEY));
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
    int row = y() + kInset + kInset / 2;
    for (const auto &[text, colour] : lines) {
      n_color(colour);
      n_draw(text.c_str(), left + kInset, row, kWidth - 2 * kInset, kRow, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP, nullptr, 0);
      row += kRow;
    }
  }

  const GraphPage &page_;
  double middle_x_ = 0, middle_y_ = 0, scale_ = kFirstScale;
  int last_x_ = 0, last_y_ = 0;
};

GraphPage::GraphPage(const Session &session) : session_(session) {
  for (std::size_t i = 0; i < kCurves; ++i) {
    auto *mark = new N_Box(0, 0, 10, 10);
    mark->box(NTK_FLAT_BOX);
    mark->color(colour_of(kHues[i]));
    marks_[i] = mark;
    entries_[i] = new Entry([this, i] { look(i); }, [] {});
    entries_[i]->textsize(N_Relief::type(RELIEF_TYPE_BODY).size);
  }
  auto *hint = new N_Box(0, 0, 10, 10);
  hint->align(NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  hint->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  hint->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  hint_ = hint;
  home_ = new N_Button(0, 0, 10, 10);
  home_->copy_label(_("Back to the middle"));
  home_->visible_focus(0);
  home_->on([this] { plot_->home(); });
  plot_ = new Plot(*this);
  made();
  look(0);
}

void GraphPage::place() {
  constexpr int kMark = 6, kLeastSide = 180, kHint = 150;
  const int side = std::max(kLeastSide, w() * 3 / 10), left = x() + kPad;
  int at = y() + kGap;
  for (std::size_t i = 0; i < kCurves; ++i) {
    marks_[i]->resize(left, at + 4, kMark, kLine - 8);
    entries_[i]->resize(left + kMark + kGap, at, side - kMark - kGap, kLine);
    at += kLine + kGap;
  }
  home_->resize(left, at, side, kLine);
  at += kLine + kGap;
  hint_->resize(left, at, side, std::clamp(y() + h() - kPad - at, 1, kHint));
  plot_->resize(left + side + kPad, y() + kGap, std::max(w() - side - 3 * kPad, 1), std::max(h() - kGap - kPad, 1));
}

void GraphPage::look(std::size_t index) {
  std::string problem;
  curves_[index].reset();
  if (entries_[index]->size() > 0) {
    try {
      auto curve = std::make_unique<Expression>(entries_[index]->value(), session_.comma);
      if (!curve->assigns().empty() && curve->assigns() != "y") throw CalcError{Problem::UnknownName, curve->assigns()};
      curve->check_for_graph();
      curves_[index] = std::move(curve);
    } catch (const CalcError &error) {
      problem = error_text(error);
    }
  }
  hint_->labelcolor(N_Relief::color(problem.empty() ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT_DANGER));
  hint_->copy_label(problem.empty() ? _("Functions of x, such as x² − 2 or sin(x). Angles are in radians; x° is one in degrees. "
                                       "Drag to move, turn the wheel for larger or smaller.")
                                    : problem.c_str());
  plot_->redraw();
  redraw();
}

}  // namespace nexo
