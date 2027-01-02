// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "overlay.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kEdge = 24, kHeader = 64, kRibbon = 92, kHints = 36, kFade = 110, kSide = 190;
constexpr int kGap = 3;  // around the frame of a page in the ribbon
constexpr int kLeastHeight = 420;
constexpr double kPart = 0.66;  // of the screen's height, with what fades
constexpr double kFrame = 1.0 / 60, kSecond = 1;
constexpr std::chrono::duration<double> kSlide{0.25};

std::string now_as(const char *format) {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  std::array<char, 128> text{};
// Not a literal, as each language orders a date its own way.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  return {text.data(), std::strftime(text.data(), text.size(), format, &local)};
#pragma GCC diagnostic pop
}

void draw_icon(const std::vector<std::string> &names, int x, int y, int size, unsigned colour) {
  for (const std::string &name : names)
    if (N_Image *icon = nde::first_icon({name.c_str()}, size, colour)) return icon->draw(x + (size - icon->w()) / 2, y);
}

double eased(double part) { return 1 - std::pow(1 - part, 3); }

}  // namespace

// At the left: settings, functions and the rest. Up and down chooses at once, as there is little to read.
class Overlay::Kinds : public N_Widget {
 public:
  Kinds(int x, int y, int w, int h, const std::vector<PlaceGroup> &groups, std::function<void(std::size_t)> chosen)
      : N_Widget(x, y, w, h), groups_(groups), chosen_(std::move(chosen)) {
    visible_focus(1);
  }

  std::size_t current() const { return current_; }
  void show_as(std::size_t kind) {
    current_ = kind;
    redraw();
  }

  int handle(int event) override {
    switch (event) {
      case NTK_FOCUS:
      case NTK_UNFOCUS: redraw(); return 1;
      case NTK_ENTER: return 1;
      case NTK_PUSH: {
        take_focus();
        const int at = (Ntk::event_y() - y()) / kEach;
        if (at >= 0 && at < static_cast<int>(groups_.size())) choose(static_cast<std::size_t>(at));
        return 1;
      }
      case NTK_KEYBOARD:
        if (Ntk::event_key() == NTK_Up) {
          if (current_ > 0) choose(current_ - 1);
          return 1;
        }
        if (Ntk::event_key() == NTK_Down) {
          if (current_ + 1 < groups_.size()) choose(current_ + 1);
          return 1;
        }
        return 0;
      default: return N_Widget::handle(event);
    }
  }

 protected:
  void draw() override {
    n_color(color());
    n_rectf(x(), y(), w(), h());
    constexpr int kIcon = 24, kInset = 16;
    constexpr double kMostRound = 18;
    for (std::size_t i = 0; i < groups_.size(); ++i) {
      const int top = y() + static_cast<int>(i) * kEach, high = kEach - 2 * kGap;
      const bool now = i == current_;
      const double round = std::min(nde::corner_of(high), kMostRound);
      if (now) {
        N_Theme::fill_rounded(x(), top, w(), high, round, N_Relief::color(RELIEF_CHOSEN));
        if (Ntk::focus() == this) N_Theme::line_rounded(x(), top, w(), high, round, N_Relief::color(RELIEF_ACCENT), 2);
      }
      const unsigned colour = N_Relief::color(now ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY);
      draw_icon(groups_[i].icons, x() + kInset, top + (high - kIcon) / 2, kIcon, colour);
      n_font(now ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
      n_color(colour);
      const int left = x() + 2 * kInset + kIcon, room = x() + w() - kInset - left;
      n_draw(nde::shortened(groups_[i].label, room).c_str(), left, top, room, high, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
    }
  }

 private:
  static constexpr int kEach = 60;
  void choose(std::size_t kind) {
    if (kind != current_) chosen_(kind);
  }

  const std::vector<PlaceGroup> &groups_;
  std::function<void(std::size_t)> chosen_;
  std::size_t current_ = 0;
};

// The pages side by side; where there is no room for all, the others pass by the one in use.
class Overlay::Ribbon : public N_Widget {
 public:
  Ribbon(int x, int y, int w, int h, const std::vector<Place> &places, std::function<void(std::size_t)> chosen)
      : N_Widget(x, y, w, h), places_(&places), chosen_(std::move(chosen)) {
    visible_focus(1);
  }
  ~Ribbon() override { Ntk::remove_timeout(on_step, this); }

  std::size_t current() const { return current_; }
  // Others, without a way from one to the other.
  void show_places(const std::vector<Place> &places, std::size_t current) {
    places_ = &places;
    current_ = current;
    at_ = static_cast<double>(current);
    redraw();
  }
  bool go(int by) {
    const auto next = static_cast<std::ptrdiff_t>(current_) + by;
    if (next < 0 || next >= static_cast<std::ptrdiff_t>(places().size())) return false;
    choose(static_cast<std::size_t>(next));
    return true;
  }
  void choose(std::size_t place) {
    if (place >= places().size() || place == current_) return;
    current_ = place;
    if (N_Relief::reduced_motion()) at_ = static_cast<double>(place);
    else if (!Ntk::has_timeout(on_step, this)) Ntk::add_timeout(kFrame, on_step, this);
    redraw();
    chosen_(place);
  }

  int handle(int event) override {
    switch (event) {
      case NTK_FOCUS:
      case NTK_UNFOCUS: redraw(); return 1;
      case NTK_ENTER: return 1;
      case NTK_PUSH: {
        const int from = Ntk::event_x() - x() + scrolled();
        take_focus();
        if (from >= 0) choose(static_cast<std::size_t>(from / kEach));
        return 1;
      }
      case NTK_MOUSEWHEEL: go(Ntk::event_dy() + Ntk::event_dx()); return 1;
      case NTK_KEYBOARD:
        if (Ntk::event_key() == NTK_Left) return go(-1) ? 1 : 0;  // further left are the kinds
        if (Ntk::event_key() == NTK_Right) return go(1), 1;
        return 0;
      default: return N_Widget::handle(event);
    }
  }

 protected:
  void draw() override {
    n_push_clip(x(), y(), w(), h());
    n_color(color());
    n_rectf(x(), y(), w(), h());
    for (std::size_t i = 0; i < places().size(); ++i) {
      const int left = x() + static_cast<int>(i) * kEach - scrolled();
      if (left + kEach < x() || left > x() + w()) continue;
      const bool now = i == current_;
      constexpr int kIcon = 28, kAbove = 12, kText = 22;
      if (now) {
        const double round = nde::corner_of(h() - 2 * kGap);
        N_Theme::fill_rounded(left + kGap, y() + kGap, kEach - 2 * kGap, h() - 2 * kGap, std::min(round, kMostRound), N_Relief::color(RELIEF_CHOSEN));
        if (Ntk::focus() == this)
          N_Theme::line_rounded(left + kGap, y() + kGap, kEach - 2 * kGap, h() - 2 * kGap, std::min(round, kMostRound), N_Relief::color(RELIEF_ACCENT), 2);
      }
      const unsigned colour = N_Relief::color(now ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY);
      draw_icon(places()[i].icons, left + (kEach - kIcon) / 2, y() + kAbove, kIcon, colour);
      n_font(now ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
      n_color(colour);
      n_draw(nde::shortened(places()[i].label, kEach - 4 * kGap).c_str(), left, y() + kAbove + kIcon + kGap, kEach, kText, NTK_ALIGN_CENTER, nullptr, 0);
    }
    n_pop_clip();
  }

 private:
  static constexpr int kEach = 124;
  static constexpr double kMostRound = 18;
  static void on_step(void *data) {
    auto *self = static_cast<Ribbon *>(data);
    constexpr double kFaster = 0.25, kThere = 0.01;  // a quarter of the way each time
    const double to = static_cast<double>(self->current_);
    self->at_ += (to - self->at_) * kFaster;
    if (std::abs(to - self->at_) < kThere) self->at_ = to;
    else Ntk::repeat_timeout(kFrame, on_step, data);
    self->redraw();
  }

  const std::vector<Place> &places() const { return *places_; }
  // So far that the one in use is in the middle, but never past the ends. Few are in the middle themselves.
  int scrolled() const {
    const int all = static_cast<int>(places().size()) * kEach;
    if (all <= w()) return (all - w()) / 2;
    return std::clamp(static_cast<int>(std::lround((at_ + 0.5) * kEach)) - w() / 2, 0, all - w());
  }

  const std::vector<Place> *places_;
  std::function<void(std::size_t)> chosen_;
  std::size_t current_ = 0;
  double at_ = 0;  // the one in the middle now
};

// Below it: from the ground to nothing. Only where windows can be see-through.
class Overlay::Fade : public N_Shell_Window {
 public:
  explicit Fade(std::function<void()> pressed) : N_Shell_Window(kFade, kFade), pressed_(std::move(pressed)) {
    end();
    xclass("nexo-overlay-shade");
    copy_label(_("Settings"));
    layer(OVERLAY);
    edges(EDGE_TOP | EDGE_LEFT | EDGE_RIGHT);
    keyboard(KEYBOARD_NEVER);
    background_opacity(0);
  }
  void below(int y) { gap(0, y, 0, 0); }
  int handle(int event) override {
    if (event == NTK_PUSH) return pressed_(), 1;
    return N_Shell_Window::handle(event);
  }

 protected:
  void draw() override {
    color(N_Relief::color(RELIEF_GROUND));
    N_Shell_Window::draw();
    unsigned char red = 0, green = 0, blue = 0;
    Ntk::get_color(color(), red, green, blue);
    constexpr std::size_t kParts = 4;  // red, green, blue and how solid
    std::array<unsigned char, kFade * kParts> line{};
    for (std::size_t i = 0; i < kFade; ++i) {
      // Slower at both ends, so that no edge is seen.
      const double part = 1 - (static_cast<double>(i) + 0.5) / kFade, solid = part * part * (3 - 2 * part);
      const auto value = static_cast<unsigned char>(std::lround(255 * solid));
      std::ranges::copy(std::array<unsigned char, kParts>{red, green, blue, value}, line.begin() + static_cast<std::ptrdiff_t>(i * kParts));
    }
    const N_RGB_Image column(line.data(), 1, kFade, kParts);
    const std::unique_ptr<N_Image> wide(column.copy(w(), kFade));
    wide->draw(0, 0);
  }

 private:
  std::function<void()> pressed_;
};

Overlay::Overlay(std::string program, std::optional<nde::PadKind> pad, bool with_music)
    : N_Shell_Window(kLeastHeight, kLeastHeight), groups_(overlay_groups(with_music)), opened_(groups_.size()) {
  copy_label(_("Settings"));
  xclass("nexo-settings");
  layer(OVERLAY);
  edges(EDGE_TOP | EDGE_LEFT | EDGE_RIGHT);
  keyboard(KEYBOARD_ALWAYS);
  color(N_Relief::color(RELIEF_GROUND));
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_xywh(x, y, width, height, 0);
  size(width, std::min(std::max(static_cast<int>(height * kPart) - kFade, kLeastHeight), height));

  const auto text = [this](int left, int top, int w, int h, int letters, Relief_Role role, N_Align align) {
    auto *box = new N_Box(left, top, w, h);
    box->labelsize(letters);
    box->labelcolor(N_Relief::color(role));
    box->align(align | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    return box;
  };
  const int small = N_Relief::type(RELIEF_TYPE_BODY).size;
  constexpr int kTime = 130;
  time_ = text(kEdge, 0, kTime, kHeader, N_Relief::type(RELIEF_TYPE_2XL).size, RELIEF_TEXT, NTK_ALIGN_LEFT);
  time_->labelfont(NTK_HELVETICA_BOLD);
  date_ = text(kEdge + kTime, 0, width / 2 - kTime - kEdge, kHeader, small, RELIEF_TEXT_SECONDARY, NTK_ALIGN_LEFT);
  battery_ = text(width / 2, 0, width / 2 - kEdge, kHeader, small, RELIEF_TEXT_SECONDARY, NTK_ALIGN_RIGHT);
  kinds_ = new Kinds(kEdge, kHeader + kGap, kSide, h() - kHeader - kGap - kHints, groups_, [this](std::size_t kind) { choose_kind(kind); });
  kinds_->color(color());
  const int beside = 2 * kEdge + kSide;
  ribbon_ = new Ribbon(beside, kHeader, width - beside, kRibbon, groups_.front().places, [this](std::size_t place) { open(place); });
  ribbon_->color(color());
  content_ = new SettingsWindow(groups_.front().places.front().page, std::move(program), true);
  content_->on_leave([this] { leave(); });
  add(content_);
  content_->color(color());
  content_->resize(beside, kHeader + kRibbon, width - beside, h() - kHeader - kRibbon - kHints);
  content_->show();
  begin();
  hints_ = text(kEdge, h() - kHints, width - 2 * kEdge, kHints, N_Relief::type(RELIEF_TYPE_CAPTION).size, RELIEF_TEXT_MUTED, NTK_ALIGN_CENTER);
  end();
  using nde::PadKey;
  const auto key = [pad](PadKey which, const char *otherwise) { return pad ? nde::pad_key_label(which, *pad) : std::string(otherwise); };
  const std::array<std::pair<std::string, std::string>, 5> hints{{
      {key(PadKey::LeftTrigger, "Ctrl+Page Up") + " / " + key(PadKey::RightTrigger, "Ctrl+Page Down"), _("kinds")},
      {key(PadKey::LeftShoulder, "Page Up") + " / " + key(PadKey::RightShoulder, "Page Down"), _("pages")},
      {key(PadKey::South, _("Space")), _("choose")},
      {key(PadKey::East, "Esc"), _("close")},
      {pad ? nde::pad_key_label(PadKey::North, *pad) : "", _("keyboard")}}};
  std::string line;
  for (const auto &[which, what] : hints)
    if (!which.empty()) line += (line.empty() ? "" : "      ") + which + "  " + what;
  hints_->copy_label(line.c_str());
  show_now();
  callback([](N_Widget *w, void *) { static_cast<Overlay *>(w)->leave(); });
}

Overlay::~Overlay() {
  Ntk::remove_timeout(on_step, this);
  Ntk::remove_timeout(on_second, this);
}

void Overlay::open(std::size_t place) {
  opened_[kinds_->current()] = place;
  content_->open(groups_[kinds_->current()].places[place].page);
}

void Overlay::choose_kind(std::size_t kind, bool last) {
  if (kind >= groups_.size()) return;
  const std::size_t place = last ? groups_[kind].places.size() - 1 : opened_[kind];
  // What has the keyboard on the page goes away with it.
  if (Ntk::focus() != kinds_) ribbon_->take_focus();
  kinds_->show_as(kind);
  ribbon_->show_places(groups_[kind].places, place);
  open(place);
}

void Overlay::go(int by) {
  if (ribbon_->go(by)) return;
  const std::size_t kind = kinds_->current();
  if (by < 0 && kind > 0) return choose_kind(kind - 1, true);
  if (by < 0 || kind + 1 >= groups_.size()) return;
  opened_[kind + 1] = 0;  // one after the other
  choose_kind(kind + 1);
}

void Overlay::show_now() {
  // TRANSLATORS: the time in the overlay, for strftime(): "%H:%M" or such as "%I:%M %p"
  // xgettext:no-c-format
  const char *const time = _("%H:%M");
  // TRANSLATORS: the date in the overlay, for strftime(); %A is the weekday, %e the day and %B the month
  // xgettext:no-c-format
  const char *const date = _("%A, %B %e");
  time_->copy_label(now_as(time).c_str());
  std::string day = now_as(date);
  if (const std::size_t gap = day.find("  "); gap != std::string::npos) day.erase(gap, 1);  // %e of one digit
  date_->copy_label(day.c_str());
  std::string batteries;
  for (const nde::Battery &one : content_->batteries())
    if (one.kind == nde::Battery::Kind::Gamepad || one.kind == nde::Battery::Kind::Computer)
      batteries += (batteries.empty() ? "" : "   ·   ") + nde::battery_name(one) + "  " + nde::battery_text(one);
  battery_->copy_label(batteries.c_str());
  redraw();
}

void Overlay::on_second(void *data) {
  static_cast<Overlay *>(data)->show_now();
  Ntk::repeat_timeout(kSecond, on_second, data);
}

// Of the top edge: it comes from above the screen.
void Overlay::move_to(int y) {
  gap(0, y, 0, 0);
  if (fade_) fade_->below(y + h());
}

void Overlay::show() {
  if (shown()) return N_Shell_Window::show();
  const bool still = N_Relief::reduced_motion() || !nde::composited();
  move_to(still ? 0 : -h());
  if (nde::composited()) {
    fade_ = std::make_unique<Fade>([this] { leave(); });
    fade_->below(still ? h() : 0);
    fade_->show();
  }
  N_Shell_Window::show();
  ribbon_->take_focus();
  Ntk::add_timeout(kSecond, on_second, this);
  if (still) return;
  began_ = std::chrono::steady_clock::now();
  Ntk::add_timeout(kFrame, on_step, this);
}

void Overlay::leave() {
  if (std::exchange(leaving_, true)) return;
  if (N_Relief::reduced_motion() || !nde::composited()) {
    if (fade_) fade_->hide();
    return hide();
  }
  began_ = std::chrono::steady_clock::now();
  Ntk::remove_timeout(on_step, this);
  step();
}

void Overlay::on_step(void *data) { static_cast<Overlay *>(data)->step(); }

void Overlay::step() {
  const double part = std::min((std::chrono::steady_clock::now() - began_) / kSlide, 1.0);
  const double out = leaving_ ? 1 - eased(1 - part) : 1 - eased(part);  // how much of it is above the screen
  move_to(-static_cast<int>(std::lround(out * (h() + (leaving_ ? kFade : 0)))));
  if (part < 1) {
    Ntk::add_timeout(kFrame, on_step, this);
  } else if (leaving_) {
    if (fade_) fade_->hide();
    hide();
  }
}

int Overlay::handle(int event) {
  if (event == NTK_KEYBOARD || event == NTK_SHORTCUT) {
    const int key = Ntk::event_key();
    if (key == NTK_Escape) return leave(), 1;
    if (key == NTK_Page_Up || key == NTK_Page_Down) {
      const int by = key == NTK_Page_Up ? -1 : 1;
      if (!Ntk::event_ctrl()) go(by);
      else if (by > 0 || kinds_->current() > 0) choose_kind(kinds_->current() + static_cast<std::size_t>(by));
      return 1;
    }
    // What has the keyboard, and the page around it, have had it before: there is nothing further.
    if (event == NTK_KEYBOARD && (key == NTK_Down || key == NTK_Up)) {
      if (key == NTK_Up) ribbon_->take_focus();
      else if (Ntk::focus() == ribbon_) content_->take_keyboard();
      return 1;
    }
    const bool at_kinds = Ntk::focus() == kinds_;
    if (event == NTK_KEYBOARD && (key == NTK_Left || key == NTK_Right || (at_kinds && key == ' '))) {
      if (key == NTK_Left) kinds_->take_focus();
      else if (at_kinds) ribbon_->take_focus();
      return 1;
    }
  }
  return N_Shell_Window::handle(event);
}

}  // namespace nexo
