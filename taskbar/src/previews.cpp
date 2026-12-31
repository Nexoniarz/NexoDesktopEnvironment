// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "previews.hpp"

#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/N_Tooltip.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kEdge = 8, kGap = 4, kRadius = 14;
constexpr int kInside = 8, kTitle = 28, kPictureWidth = 208, kPictureHeight = 124;
constexpr int kCardWidth = kPictureWidth + 2 * kInside, kCardHeight = kTitle + kPictureHeight + 2 * kInside;
constexpr int kCardRadius = 10, kPictureRadius = 6;
constexpr int kIcon = 18, kLargeIcon = 48, kCross = 24, kCrossIcon = 14;
constexpr double kEvery = 1.0;  // seconds between two pictures

// Makes the corners of the pixels see-through, softly.
void round_corners(IconPixels &picture, double radius) {
  const double r = std::min({radius, picture.width / 2.0, picture.height / 2.0});
  const int side = static_cast<int>(std::ceil(r));
  for (int y = 0; y < side; ++y)
    for (int x = 0; x < side; ++x) {
      const double covered = std::clamp(r + 0.5 - std::hypot(r - x - 0.5, r - y - 0.5), 0.0, 1.0);
      for (const int column : {x, picture.width - 1 - x})
        for (const int row : {y, picture.height - 1 - y}) {
          unsigned char &alpha = picture.pixels[4 * (static_cast<std::size_t>(row) * static_cast<std::size_t>(picture.width) +
                                                     static_cast<std::size_t>(column)) + 3];
          alpha = static_cast<unsigned char>(std::lround(alpha * covered));
        }
    }
}

class Card : public N_Widget {
 public:
  Card(int x, int y, const Task &task, const std::string &program, N_Image *icon, bool active, const Previews::Host &host)
      : N_Widget(x, y, kCardWidth, kCardHeight), window(task.window), host_(host), icon_(icon), is_active_(active) {
    copy_label((task.title.empty() ? program : printable(task.title)).c_str());
  }

  void look(double scale) {
    IconPixels now = host_.picture(window, static_cast<int>(kPictureWidth * scale), static_cast<int>(kPictureHeight * scale));
    if (now.pixels.empty()) return;  // the last one, or the icon
    round_corners(now, kPictureRadius * scale);
    const N_RGB_Image borrowed(now.pixels.data(), now.width, now.height, 4);
    picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
    picture_->scale(static_cast<int>(now.width / scale), static_cast<int>(now.height / scale), 1, 1);
    redraw();
  }

  int handle(int event) override {
    switch (event) {
      case NTK_ENTER:
      case NTK_MOVE:
      case NTK_LEAVE: {
        const bool here = event != NTK_LEAVE, cross = here && on_cross();
        if (here != is_under_ || cross != is_on_cross_) redraw();
        is_under_ = here;
        is_on_cross_ = cross;
        return 1;
      }
      case NTK_PUSH: return 1;
      case NTK_RELEASE:
        if (!Ntk::event_inside(this)) return 1;
        // The calls may end this widget: nothing of it is used afterwards.
        if (Ntk::event_button() == NTK_MIDDLE_MOUSE || on_cross()) host_.close(window);
        else if (Ntk::event_button() == NTK_LEFT_MOUSE) host_.activate(window);
        return 1;
      default: return N_Widget::handle(event);
    }
  }

  const xcb_window_t window;

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    if (is_under_ || is_active_)
      N_Theme::fill_rounded(x(), y(), w(), h(), kCardRadius, N_Relief::color(is_under_ ? RELIEF_LINE : RELIEF_WELL));
    const int middle = y() + kInside + (kTitle - kGap) / 2;
    int left = x() + kInside;
    if (icon_) {
      icon_->draw(left, middle - icon_->h() / 2);
      left += icon_->w() + kInside;
    }
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    const int room = cross_x() - kGap - left;
    n_draw(shortened(label(), room).c_str(), left, middle - kCross / 2, room, kCross, NTK_ALIGN_LEFT, nullptr, 0);
    if (is_on_cross_) N_Theme::fill_rounded(cross_x(), cross_y(), kCross, kCross, kCross / 2.0, N_Relief::color(RELIEF_DANGER));
    if (N_Image *cross = first_icon({"window-close-symbolic"}, kCrossIcon))
      cross->draw(cross_x() + (kCross - cross->w()) / 2, cross_y() + (kCross - cross->h()) / 2);
    N_Image *shown = picture_ ? picture_.get() : first_large();
    if (shown) shown->draw(x() + (w() - shown->w()) / 2, y() + kInside + kTitle + (kPictureHeight - shown->h()) / 2);
  }

 private:
  int cross_x() const { return x() + w() - kInside - kCross; }
  int cross_y() const { return y() + kInside + (kTitle - kGap - kCross) / 2; }
  bool on_cross() const { return Ntk::event_inside(cross_x(), cross_y(), kCross, kCross) != 0; }
  // Of a window that isn't shown there is no picture.
  N_Image *first_large() {
    if (!large_ && icon_) {
      large_.reset(icon_->copy());
      large_->scale(kLargeIcon, kLargeIcon, 1, 1);
    }
    return large_.get();
  }

  const Previews::Host &host_;
  N_Image *icon_;
  std::unique_ptr<N_Image> large_;
  std::unique_ptr<N_RGB_Image> picture_;
  bool is_active_, is_under_ = false, is_on_cross_ = false;
};

}  // namespace

Previews::Previews(Host host) : N_Menu_Window(kCardWidth, kCardHeight), host_(std::move(host)) {
  copy_label(_("Windows"));
  end();
  set_menu_window();
  set_override();  // the window manager leaves it alone
}

Previews::~Previews() { Ntk::remove_timeout(on_look, this); }

std::size_t Previews::most(int width, int height, bool standing) {
  const int count = standing ? (height - 2 * kEdge + kGap) / (kCardHeight + kGap) : (width - 2 * kEdge + kGap) / (kCardWidth + kGap);
  return static_cast<std::size_t>(std::max(count, 0));
}

void Previews::set(const std::vector<Task> &windows, xcb_window_t active, N_Image *icon, const std::string &program, bool standing) {
  windows_ = windows;
  active_ = active;
  while (children() > 0) {  // later: one of them may have called us
    N_Widget *old = child(children() - 1);
    remove(old);
    Ntk::delete_widget(old);
  }
  const int count = std::max(static_cast<int>(windows.size()), 1);
  const auto length = [count](int one) { return count * (one + kGap) - kGap + 2 * kEdge; };
  size(standing ? kCardWidth + 2 * kEdge : length(kCardWidth), standing ? length(kCardHeight) : kCardHeight + 2 * kEdge);
  N_Group *before = N_Group::current();
  begin();
  int at = kEdge;
  for (const Task &task : windows) {
    new Card(standing ? kEdge : at, standing ? at : kEdge, task, program, icon, task.window == active, host_);
    at += (standing ? kCardHeight : kCardWidth) + kGap;
  }
  end();
  N_Group::current(before);
  look();
  redraw();
}

bool Previews::shows(const std::vector<Task> &windows, xcb_window_t active) {
  const auto same = [](const Task &a, const Task &b) { return a.window == b.window && a.title == b.title; };
  return shown() && active == active_ && std::ranges::equal(windows, windows_, same);
}

void Previews::present() {
  N_Tooltip::enter(static_cast<N_Widget *>(nullptr));
  show();
  round_window(*this, kRadius, Height::Window);
  Ntk::remove_timeout(on_look, this);
  Ntk::add_timeout(kEvery, on_look, this);
}

void Previews::look() {
  const double scale = Ntk::screen_scale(screen_num());
  for (int i = 0; i < children(); ++i) static_cast<Card *>(child(i))->look(scale);
}

void Previews::on_look(void *data) {
  auto *self = static_cast<Previews *>(data);
  if (!self->shown()) return;
  self->look();
  Ntk::repeat_timeout(kEvery, on_look, data);
}

bool Previews::under_pointer() {
  if (!shown()) return false;
  int x = 0, y = 0;
  Ntk::get_mouse(x, y);
  return x >= x_root() && y >= y_root() && x < x_root() + w() && y < y_root() + h();
}

void Previews::hide() {
  Ntk::remove_timeout(on_look, this);
  N_Menu_Window::hide();
}

void Previews::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) n_rectf(0, 0, w(), h(), N_Relief::color(RELIEF_PLANE));
  draw_children();
}

}  // namespace nde
