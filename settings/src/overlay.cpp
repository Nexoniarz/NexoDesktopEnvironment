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

constexpr int kEdge = 24, kHeader = 64, kRibbon = 92, kHints = 36, kFade = 110;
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

double eased(double part) { return 1 - std::pow(1 - part, 3); }

}  // namespace

// The pages side by side; the one in use stays in the middle, and the others pass by.
class Overlay::Ribbon : public N_Widget {
 public:
  Ribbon(int x, int y, int w, int h, const std::vector<Place> &places, std::function<void(std::size_t)> chosen)
      : N_Widget(x, y, w, h), places_(places), chosen_(std::move(chosen)) {
    visible_focus(1);
  }
  ~Ribbon() override { Ntk::remove_timeout(on_step, this); }

  std::size_t current() const { return current_; }
  void go(int by) {
    const auto count = static_cast<std::ptrdiff_t>(places_.size());
    const std::ptrdiff_t next = std::clamp(static_cast<std::ptrdiff_t>(current_) + by, std::ptrdiff_t{0}, count - 1);
    choose(static_cast<std::size_t>(next));
  }
  void choose(std::size_t place) {
    if (place >= places_.size() || place == current_) return;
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
        const double place = at_ + static_cast<double>(Ntk::event_x() - x() - w() / 2) / kEach;
        take_focus();
        if (const double near = std::round(place); near >= 0) choose(static_cast<std::size_t>(near));
        return 1;
      }
      case NTK_MOUSEWHEEL: go(Ntk::event_dy() + Ntk::event_dx()); return 1;
      case NTK_KEYBOARD:
        if (Ntk::event_key() == NTK_Left) return go(-1), 1;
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
    for (std::size_t i = 0; i < places_.size(); ++i) {
      const double from = static_cast<double>(i) - at_;
      const int left = x() + w() / 2 + static_cast<int>(std::lround(from * kEach)) - kEach / 2;
      if (left + kEach < x() || left > x() + w()) continue;
      const bool now = i == current_;
      constexpr int kIcon = 28, kAbove = 12, kText = 22, kGap = 3;
      if (now) {
        const double round = nde::corner_of(h() - 2 * kGap);
        N_Theme::fill_rounded(left + kGap, y() + kGap, kEach - 2 * kGap, h() - 2 * kGap, std::min(round, kMostRound), N_Relief::color(RELIEF_CHOSEN));
        if (Ntk::focus() == this)
          N_Theme::line_rounded(left + kGap, y() + kGap, kEach - 2 * kGap, h() - 2 * kGap, std::min(round, kMostRound), N_Relief::color(RELIEF_ACCENT), 2);
      }
      const unsigned colour = N_Relief::color(now ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY);
      for (const std::string &name : places_[i].icons)
        if (N_Image *icon = nde::first_icon({name.c_str()}, kIcon, colour)) {
          icon->draw(left + (kEach - icon->w()) / 2, y() + kAbove);
          break;
        }
      n_font(now ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
      n_color(colour);
      n_draw(nde::shortened(places_[i].label, kEach - 4 * kGap).c_str(), left, y() + kAbove + kIcon + kGap, kEach, kText, NTK_ALIGN_CENTER, nullptr, 0);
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

  const std::vector<Place> &places_;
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
    : N_Shell_Window(kLeastHeight, kLeastHeight), places_(overlay_places(with_music)) {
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
  ribbon_ = new Ribbon(0, kHeader, width, kRibbon, places_, [this](std::size_t place) { open(place); });
  ribbon_->color(color());
  content_ = new SettingsWindow(places_.front().page, std::move(program), true);
  add(content_);
  content_->color(color());
  content_->resize(0, kHeader + kRibbon, width, h() - kHeader - kRibbon - kHints);
  content_->show();
  begin();
  hints_ = text(kEdge, h() - kHints, width - 2 * kEdge, kHints, N_Relief::type(RELIEF_TYPE_CAPTION).size, RELIEF_TEXT_MUTED, NTK_ALIGN_CENTER);
  end();
  using nde::PadKey;
  const auto key = [pad](PadKey which, const char *otherwise) { return pad ? nde::pad_key_label(which, *pad) : std::string(otherwise); };
  const std::array<std::pair<std::string, std::string>, 4> hints{{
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

void Overlay::open(std::size_t place) { content_->open(places_[place].page); }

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
      ribbon_->go(key == NTK_Page_Up ? -1 : 1);
      return 1;
    }
    // What has the keyboard, and the page around it, have had it before: there is nothing further.
    if (event == NTK_KEYBOARD && (key == NTK_Down || key == NTK_Up)) {
      if (key == NTK_Up) ribbon_->take_focus();
      else if (Ntk::focus() == ribbon_) content_->take_keyboard();
      return 1;
    }
  }
  return N_Shell_Window::handle(event);
}

}  // namespace nexo
