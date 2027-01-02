// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "area.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Group.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Return_Button.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>
#include <thread>
#include <utility>

#include "i18n.hpp"
#include "look.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kPad = 12, kHigh = 32, kKey = 36, kGap = 8;
constexpr std::array kDelays{0, 3, 5, 10};  // seconds

// A card for the keys, as a menu has one.
class Keys : public N_Group {
 public:
  using N_Group::N_Group;

 protected:
  void draw() override {
    N_Theme::fill_rounded(x(), y(), w(), h(), corner_of(h()), N_Relief::color(RELIEF_PLANE));
    N_Theme::line_rounded(x(), y(), w(), h(), static_cast<int>(corner_of(h())), N_Relief::rgb(RELIEF_LINE), 1);
    draw_children();
  }
};

}  // namespace

double AreaWindow::scale() const { return Ntk::screen_scale(0); }  // NTK's units are larger than pixels

AreaWindow::AreaWindow(const Shot &shot, std::vector<Area> windows, bool at_once)
    : N_Double_Window(0, 0, 1, 1), shot_(shot), windows_([&] {
        for (Area &a : windows) {
          const auto units = [](int pixels) { return static_cast<int>(std::lround(pixels / Ntk::screen_scale(0))); };
          a = {units(a.x), units(a.y), units(a.w), units(a.h)};
        }
        return std::move(windows);
      }()),
      at_once_(at_once), dark_(shot.rgb),
      selection_(static_cast<int>(std::ceil(shot.w / Ntk::screen_scale(0))), static_cast<int>(std::ceil(shot.h / Ntk::screen_scale(0)))) {
  size(static_cast<int>(std::ceil(shot.w / scale())), static_cast<int>(std::ceil(shot.h / scale())));
  add_keys();
  end();
  resizable(nullptr);
  border(0);
  set_override();
  for (unsigned char &part : dark_) part = static_cast<unsigned char>(part * 2 / 5);
  constexpr int kDepth = 3;
  bright_picture_ = std::make_unique<N_RGB_Image>(shot_.rgb.data(), shot.w, shot.h, kDepth);
  dark_picture_ = std::make_unique<N_RGB_Image>(dark_.data(), shot.w, shot.h, kDepth);
  for (const auto &picture : {bright_picture_.get(), dark_picture_.get()}) picture->scale(w(), h(), 0, 1);
  cursor(NTK_CURSOR_CROSS);
}

// None of them takes the keyboard: Enter, Escape and the arrows are for the rectangle.
void AreaWindow::add_keys() {
  keys_ = new Keys(0, 0, 10, kKey + 2 * kGap);
  int at = kGap;
  const auto put = [&at](N_Widget *part) {
    int wide = 0, high = 0;
    part->natural_size(wide, high);
    part->resize(at, kGap, wide, kKey);
    part->clear_visible_focus();
    at += wide + kGap;
  };
  const auto add = [&]<class Key>(Key *key, const char *name, const char *tip, auto run) {
    key->copy_label(name);
    key->copy_tooltip(tip);
    key->on(std::move(run));
    put(key);
  };
  delay_ = new N_Segmented(0, 0, 10, kKey);
  for (const int seconds : kDelays)
    // TRANSLATORS: seconds, very short
    delay_->add((seconds == 0 ? std::string(_("At once")) : nde::format(_("%d s"), seconds)).c_str(), _("Wait, and take this place as it is then"));
  delay_->value(0);
  put(delay_);
  add(new N_Button(0, 0, 10, kKey), _("Start again"), _("Draw another rectangle (right mouse button)"), [this] { again(); });
  add(new N_Button(0, 0, 10, kKey), _("Draw on it"), _("Open it in the editor"), [this] { take(true); });
  add(new N_Button(0, 0, 10, kKey), _("Cancel"), _("No picture (Escape)"), [this] { done_ = true; });
  add(new N_Return_Button(0, 0, 10, kKey), _("Take it"), _("Enter, or a double click on it"), [this] { take(false); });
  keys_->end();
  keys_->resizable(nullptr);
  keys_->size(at, keys_->h());
  keys_->hide();
}

// Below the rectangle, or above it, or in it where the screen has no more room.
void AreaWindow::place_keys() {
  const Area &area = selection_.area();
  const bool wanted = !area.empty() && !selection_.dragging();
  if (!wanted) return keys_->hide();
  const int below = area.y + area.h + 2 * kPad + kHigh, above = area.y - kPad - keys_->h();
  const int top = below + keys_->h() + kPad <= h() ? below : above >= kPad ? above : h() - keys_->h() - 2 * kPad;
  keys_->position(std::clamp(area.x + (area.w - keys_->w()) / 2, kPad, std::max(w() - keys_->w() - kPad, kPad)), top);
  keys_->show();
}

bool AreaWindow::grab() {
  // The key that has started us may still be down, and the window manager has the keyboard until it isn't.
  constexpr int kTries = 100;
  constexpr auto kPause = std::chrono::milliseconds(20);
  const auto window = n_xid(this);
  constexpr unsigned kEvents = ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
  for (int i = 0; i < kTries; ++i) {
    if (XGrabKeyboard(n_display, window, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess &&
        XGrabPointer(n_display, window, False, kEvents, GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess)
      return true;
    std::this_thread::sleep_for(kPause);
  }
  return false;
}

std::optional<Choice> AreaWindow::choose() {
  show();
  wait_for_expose();
  if (!grab()) {
    hide();
    return std::nullopt;
  }
  while (!done_ && shown()) Ntk::wait();
  XUngrabKeyboard(n_display, CurrentTime);
  XUngrabPointer(n_display, CurrentTime);
  hide();
  XSync(n_display, False);
  return choice_;
}

void AreaWindow::take(bool edit) {
  const auto pixels = [this](int units) { return static_cast<int>(std::lround(units * scale())); };
  const Area &area = selection_.area();
  const auto delay = static_cast<std::size_t>(std::max(delay_->value(), 0));
  choice_ = Choice{.area = area.empty() ? Area{0, 0, shot_.w, shot_.h} : Area{pixels(area.x), pixels(area.y), pixels(area.w), pixels(area.h)},
                   .edit = edit,
                   .delay = kDelays.at(std::min(delay, kDelays.size() - 1))};
  done_ = true;
}

void AreaWindow::again() {
  selection_.clear();
  place_keys();
  point();
  redraw();
}

std::optional<Area> AreaWindow::window_here() const {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  const auto it = std::ranges::find_if(windows_, [x, y](const Area &a) { return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h; });
  if (it == windows_.end()) return std::nullopt;
  const Area seen = common(*it, {0, 0, w(), h()});
  return seen.empty() ? std::nullopt : std::optional(seen);
}

void AreaWindow::draw_label(const std::string &text, int middle, int top) const {
  n_font(NTK_HELVETICA, NTK_NORMAL_SIZE);
  const int wide = static_cast<int>(n_width(text.c_str())) + 2 * kPad;
  const int left = std::clamp(middle - wide / 2, 0, std::max(w() - wide, 0));
  N_Theme::fill_rounded(left, top, wide, kHigh, corner_of(kHigh), N_Relief::color(RELIEF_PLANE));
  n_color(N_Relief::color(RELIEF_TEXT));
  n_draw(text.c_str(), left, top, wide, kHigh, NTK_ALIGN_CENTER);
}

// With a knob at each corner and in the middle of each edge, to see that they can be drawn.
void AreaWindow::draw_edges(const Area &area) const {
  n_color(N_Relief::color(RELIEF_ACCENT));
  n_rect(area.x - 1, area.y - 1, area.w + 2, area.h + 2);
  if (selection_.dragging() || selection_.area().empty()) return;
  constexpr int kKnob = 10;
  for (const int across : {0, 1, 2})
    for (const int along : {0, 1, 2}) {
      if (across == 1 && along == 1) continue;
      const int x = area.x + area.w * across / 2 - kKnob / 2, y = area.y + area.h * along / 2 - kKnob / 2;
      N_Theme::fill_rounded(x, y, kKnob, kKnob, corner_of(kKnob), N_Relief::color(RELIEF_ACCENT));
    }
}

void AreaWindow::draw() {
  dark_picture_->draw(0, 0);
  Area area = selection_.area();
  const bool chosen = !area.empty();
  if (!chosen && !selection_.dragging()) area = window_here().value_or(Area());
  if (!area.empty()) {
    n_push_clip(area.x, area.y, area.w, area.h);
    bright_picture_->draw(0, 0);
    n_pop_clip();
    draw_edges(area);
  }
  if (!chosen)
    return draw_label(_("Draw over the part you want, or click on a window. Enter takes the whole screen, Escape nothing."), w() / 2, 2 * kPad);
  const std::string size = std::to_string(std::lround(area.w * scale())) + " × " + std::to_string(std::lround(area.h * scale()));
  const bool room = area.y + area.h + kPad + kHigh <= h();
  draw_label(size, area.x + area.w / 2, room ? area.y + area.h + kPad : std::max(area.y + kPad, 0));
  if (keys_->visible()) draw_child(*keys_);
}

void AreaWindow::point() {
  const Selection::Grip grip = selection_.grip_at(Ntk::event_x(), Ntk::event_y());
  if (keys_->visible() && Ntk::event_inside(keys_)) return cursor(NTK_CURSOR_DEFAULT);
  if (grip.none()) return cursor(NTK_CURSOR_CROSS);
  if (grip.whole()) return cursor(NTK_CURSOR_MOVE);
  if (!grip.left && !grip.right) return cursor(NTK_CURSOR_NS);
  if (!grip.top && !grip.bottom) return cursor(NTK_CURSOR_WE);
  cursor(grip.left == grip.top ? NTK_CURSOR_NWSE : NTK_CURSOR_NESW);
}

bool AreaWindow::press_key() {
  const int key = Ntk::event_key();
  if (key == NTK_Escape) done_ = true;
  if (key == NTK_Enter || key == NTK_KP_Enter) take(false);
  const int dx = key == NTK_Left ? -1 : key == NTK_Right ? 1 : 0, dy = key == NTK_Up ? -1 : key == NTK_Down ? 1 : 0;
  if ((dx == 0 && dy == 0) || selection_.area().empty()) return true;
  constexpr int kFar = 10;
  const int step = Ntk::event_state() & NTK_CTRL ? kFar : 1;
  if (Ntk::event_state() & NTK_SHIFT) selection_.grow(dx * step, dy * step);
  else selection_.move(dx * step, dy * step);
  place_keys();
  redraw();
  return true;
}

void AreaWindow::press(int event) {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  switch (event) {
    case NTK_PUSH:
      if (Ntk::event_button() != NTK_LEFT_MOUSE) {
        if (selection_.area().empty()) done_ = true;
        else again();
        return;
      }
      if (Ntk::event_clicks() > 0 && selection_.grip_at(x, y).whole()) return take(false);
      selection_.begin(x, y);
      break;
    case NTK_DRAG: selection_.drag(x, y); break;
    default: {
      if (!selection_.dragging()) return;
      const bool drawn = selection_.end();
      // A click: on the first one it takes the window there, later it changes nothing.
      if (!drawn && selection_.area().empty())
        if (const auto window = window_here()) selection_.set(*window);
      if (at_once_ && !selection_.area().empty()) return take(false);
      point();
    }
  }
  place_keys();
  redraw();
}

int AreaWindow::handle(int event) {
  switch (event) {
    case NTK_PUSH:
      if (keys_->visible() && Ntk::event_inside(keys_)) return N_Double_Window::handle(event);
      press(event);
      return 1;
    case NTK_DRAG:
    case NTK_RELEASE:
      press(event);
      return 1;
    case NTK_KEYBOARD:
    case NTK_SHORTCUT: return press_key() ? 1 : 0;
    case NTK_FOCUS: return 1;
    case NTK_ENTER:
    case NTK_MOVE:
      N_Double_Window::handle(event);  // the keys light up
      point();
      if (selection_.area().empty()) redraw();  // the window that a click would take
      return 1;
    default: return N_Double_Window::handle(event);
  }
}

namespace {

class Count : public N_Double_Window {
 public:
  static constexpr int kSide = 72;
  Count() : N_Double_Window((Ntk::w() - kSide) / 2, 2 * kPad, kSide, kSide) {
    end();
    border(0);
    set_override();
  }
  void left(int seconds) {
    left_ = seconds;
    redraw();
  }

 protected:
  void draw() override {
    n_rectf(0, 0, w(), h(), N_Relief::color(RELIEF_PLANE));
    n_font(NTK_HELVETICA_BOLD, h() / 2);
    n_color(N_Relief::color(RELIEF_ACCENT));
    n_draw(std::to_string(left_).c_str(), 0, 0, w(), h(), NTK_ALIGN_CENTER);
  }

 private:
  int left_ = 0;
};

}  // namespace

void count_down(int seconds) {
  using Clock = std::chrono::steady_clock;
  constexpr auto kGone = std::chrono::milliseconds(400);  // until it has faded away
  const auto end = Clock::now() + std::chrono::seconds(seconds);
  const auto wait_until = [](Clock::time_point when) {
    for (auto now = Clock::now(); now < when; now = Clock::now()) Ntk::wait(std::chrono::duration<double>(when - now).count());
  };
  N_Group::current(nullptr);
  Count count;
  for (int left = seconds; left > 0; --left) {
    count.left(left);
    if (!count.shown()) {
      count.show();
      round_window(count, static_cast<int>(corner_of(Count::kSide)), Height::Panel);
    }
    wait_until(end - std::chrono::seconds(left - 1) - (left == 1 ? kGone : std::chrono::milliseconds(0)));
  }
  count.hide();
  XSync(n_display, False);
  wait_until(end);
}

}  // namespace nde
