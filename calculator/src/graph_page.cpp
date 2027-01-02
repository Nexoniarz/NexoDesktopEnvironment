// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>

#include "colours.hpp"
#include "i18n.hpp"
#include "pages.hpp"

namespace nexo {

namespace {

constexpr std::array<nde::Hue, 7> kHues{nde::Hue::Blue, nde::Hue::Orange, nde::Hue::Green, nde::Hue::Violet,
                                        nde::Hue::Rose, nde::Hue::Amber,  nde::Hue::Red};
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
    for (const auto &curve : page_.curves_)
      if (curve->shown && curve->expression) draw_curve(*curve->expression, colour_of(kHues[curve->colour]));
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
    for (const auto &curve : page_.curves_) {
      if (!curve->shown || !curve->expression) continue;
      const N_Color colour = colour_of(kHues[curve->colour]);
      const double found = curve->expression->at(value, Angle::Radians);
      lines.emplace_back(std::isfinite(found) ? "y = " + number_text(found) : "–", colour);
      const double pixel = pixel_y(found);
      if (std::isfinite(found) && pixel >= y() && pixel <= y() + h())
        N_Theme::fill_rounded(at - kDot, static_cast<int>(pixel) - kDot, 2 * kDot + 1, 2 * kDot + 1, kDot, colour);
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

// The colour of a function: full while it is shown, and a click changes that.
class GraphPage::Mark : public N_Button {
 public:
  Mark(const Curve &curve, std::function<void()> press) : N_Button(0, 0, 10, 10), curve_(curve) {
    visible_focus(0);
    on(std::move(press));
    look();
  }
  void look() {
    copy_tooltip(curve_.shown ? _("Hide this function") : _("Show this function"));
    redraw();
  }

 protected:
  void draw() override {
    constexpr int kSide = 16, kLine = 2;
    const double left = x() + (w() - kSide) / 2.0, top = y() + (h() - kSide) / 2.0;
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const N_Color colour = colour_of(kHues[curve_.colour]);
    N_Theme::fill_rounded(left, top, kSide, kSide, kSide / 2.0, colour);
    if (!curve_.shown)
      N_Theme::fill_rounded(left + kLine, top + kLine, kSide - 2 * kLine, kSide - 2 * kLine, kSide / 2.0 - kLine, N_Relief::color(RELIEF_PLANE));
  }

 private:
  const Curve &curve_;
};

GraphPage::GraphPage(const Session &session) : session_(session) {
  lines_ = new N_Scroll(0, 0, 10, 10);
  lines_->type(N_Scroll::VERTICAL);
  lines_->box(NTK_FLAT_BOX);
  lines_->color(N_Relief::color(RELIEF_PLANE));
  lines_->end();
  auto *hint = new N_Box(0, 0, 10, 10);
  hint->align(NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  hint->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  hint->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  hint_ = hint;
  add_ = new N_Button(0, 0, 10, 10);
  add_->copy_label(_("Add a function"));
  add_->visible_focus(0);
  add_->on([this] {
    add().entry->take_focus();
    place();
    tell();
  });
  home_ = new N_Button(0, 0, 10, 10);
  home_->copy_label(_("Back to the middle"));
  home_->visible_focus(0);
  home_->on([this] { plot_->home(); });
  plot_ = new Plot(*this);
  add();
  made();
  tell();
}

GraphPage::Curve &GraphPage::add() {
  Curve &curve = *curves_.emplace_back(std::make_unique<Curve>());
  // The first colour that the fewest others have.
  std::array<int, kHues.size()> used{};
  for (const auto &other : curves_)
    if (other.get() != &curve) ++used[other->colour];
  curve.colour = static_cast<std::size_t>(std::ranges::min_element(used) - used.begin());
  lines_->begin();
  curve.mark = new Mark(curve, [this, &curve] {
    curve.shown = !curve.shown;
    curve.mark->look();
    plot_->redraw();
  });
  curve.entry = new Entry([this, &curve] { look(curve); }, [this, &curve] { next(&curve); });
  curve.entry->textsize(N_Relief::type(RELIEF_TYPE_BODY).size);
  curve.remove = new N_Button(0, 0, 10, 10);
  curve.remove->copy_label("×");
  curve.remove->copy_tooltip(_("Remove this function"));
  curve.remove->visible_focus(0);
  N_Relief::style(curve.remove, RELIEF_STYLE_QUIET);
  curve.remove->on([this, &curve] { remove(&curve); });
  lines_->end();
  return curve;
}

void GraphPage::remove(const Curve *curve) {
  const auto it = std::ranges::find(curves_, curve, &std::unique_ptr<Curve>::get);
  if (it == curves_.end()) return;
  if (curves_.size() == 1) return (*it)->entry->set("");
  for (N_Widget *widget : {static_cast<N_Widget *>((*it)->mark), static_cast<N_Widget *>((*it)->entry), static_cast<N_Widget *>((*it)->remove)}) {
    lines_->remove(widget);
    widget->hide();
    Ntk::delete_widget(widget);  // later: we are called by one of them
  }
  const auto after = static_cast<std::size_t>(it - curves_.begin());
  gone_.push_back(std::move(*it));  // the widgets still look at it until then
  curves_.erase(it);
  curves_[std::min(after, curves_.size() - 1)]->entry->take_focus();
  place();
  tell();
  redraw();
}

void GraphPage::next(const Curve *curve) {
  const auto it = std::ranges::find(curves_, curve, &std::unique_ptr<Curve>::get);
  if (it == curves_.end()) return;
  if (it + 1 != curves_.end()) return (void)(*(it + 1))->entry->take_focus();
  if (curves_.size() >= kMostCurves || (*it)->entry->size() == 0) return;
  add().entry->take_focus();
  place();
}

std::vector<GraphPage::Function> GraphPage::functions() const {
  std::vector<Function> out;
  for (const auto &curve : curves_)
    if (curve->entry->size() > 0) out.push_back({curve->entry->value(), curve->shown});
  return out;
}

void GraphPage::set_functions(const std::vector<Function> &functions) {
  for (std::size_t i = 0; i < std::min(functions.size(), kMostCurves); ++i) {
    Curve &curve = i < curves_.size() ? *curves_[i] : add();
    curve.shown = functions[i].shown;
    curve.mark->look();
    curve.entry->set(functions[i].text);
  }
  place();
}

void GraphPage::place() {
  constexpr int kMark = 28, kLeastSide = 180, kHint = 110, kBar = 16;
  const int side = std::max(kLeastSide, w() * 3 / 10), left = x() + kPad, top = y() + kGap, step = kLine + kGap;
  const int wanted = static_cast<int>(curves_.size()) * step;
  // What is below the functions stays in the window; they scroll.
  const int room = std::max(y() + h() - kPad - kHint - 2 * step - top, step);
  const bool scrolls = wanted > room;
  const int width = side - (scrolls ? kBar : 0), at_line = lines_->yposition();
  lines_->scroll_to(0, 0);
  lines_->resize(left, top, side, std::min(wanted, room));
  int at = top;
  for (const auto &curve : curves_) {
    curve->mark->resize(left, at, kMark, kLine);
    curve->entry->resize(left + kMark, at, width - 2 * kMark - 4, kLine);
    curve->remove->resize(left + width - kMark, at, kMark, kLine);
    at += step;
  }
  const bool last = Ntk::focus() == curves_.back()->entry;  // a new one has to be seen
  lines_->scroll_to(0, scrolls ? std::min(last ? wanted : at_line, wanted - room) : 0);
  at = top + std::min(wanted, room);
  add_->resize(left, at, side, kLine);
  if (curves_.size() < kMostCurves) add_->activate();
  else add_->deactivate();
  at += step;
  home_->resize(left, at, side, kLine);
  at += step;
  hint_->resize(left, at, side, std::clamp(y() + h() - kPad - at, 1, kHint + kLine));
  plot_->resize(left + side + kPad, top, std::max(w() - side - 3 * kPad, 1), std::max(h() - kGap - kPad, 1));
  redraw();
}

void GraphPage::look(Curve &curve) {
  curve.problem.clear();
  curve.expression.reset();
  if (curve.entry->size() > 0) {
    try {
      auto expression = std::make_unique<Expression>(curve.entry->value(), session_.comma);
      if (!expression->assigns().empty() && expression->assigns() != "y") throw CalcError{Problem::UnknownName, expression->assigns()};
      expression->check_for_graph();
      curve.expression = std::move(expression);
    } catch (const CalcError &error) {
      curve.problem = error_text(error);
    }
  }
  tell();
  plot_->redraw();
}

// What is wrong, first of all with the one that is written now.
void GraphPage::tell() {
  std::string problem;
  for (const auto &curve : curves_)
    if (!curve->problem.empty() && (problem.empty() || Ntk::focus() == curve->entry)) problem = curve->problem;
  hint_->labelcolor(N_Relief::color(problem.empty() ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT_DANGER));
  hint_->copy_label(problem.empty() ? _("Functions of x, such as x² − 2 or sin(x). Angles are in radians; x° is one in degrees. "
                                       "Drag to move, turn the wheel for larger or smaller.")
                                    : problem.c_str());
  redraw();
}

}  // namespace nexo
