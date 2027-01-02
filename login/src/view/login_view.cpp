// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "login_view.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Secret_Input.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/N_Theme.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <memory>
#include <sstream>
#include <utility>

#include "i18n.hpp"
#include "look.hpp"
#include "look_words.hpp"
#include "picture_size.hpp"
#include "portrait.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kEdge = 40, kCorner = 48;                // of the keys in the corners
constexpr int kPicture = 200, kName = 40, kGap = 48;   // on the page with everybody
constexpr int kField = 300, kLine = 40;
constexpr double kCurtainAgain = 30;                   // nobody types: the time again
constexpr double kRefresh = 1.0 / 60;
constexpr std::chrono::duration<double> kLifting{0.3};  // the curtain, all the way up

N_Color full(nde::Hue hue) {
  return hue == nde::Hue::Plain ? N_Relief::rgb(RELIEF_GROUND) : static_cast<N_Color>(nde::info(hue).rgb << 8);
}

// The colour of the whole screen: strong, but not as bright at night.
N_Color ground_of(nde::Hue hue, bool contrast) {
  if (contrast) return N_Relief::rgb(RELIEF_GROUND);
  constexpr float kDarker = 0.45F;
  return hue != nde::Hue::Plain && N_Relief::is_dark() ? N_Relief::mix(full(hue), NTK_BLACK, kDarker) : full(hue);
}

// The marks follow the mouse and the keyboard, and Enter presses as Space does.
class ScreenKey : public N_Button {
 public:
  using N_Button::N_Button;
  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE || event == NTK_FOCUS || event == NTK_UNFOCUS) redraw();
    if (event == NTK_KEYBOARD && (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter)) {
      do_callback();
      return 1;
    }
    return N_Button::handle(event);
  }
};

// Somebody with their name below, as a key.
class PersonKey : public ScreenKey {
 public:
  PersonKey(int x, int y, int side, int name, const Account &account, const Backing &backing, N_Color text, int size)
      : ScreenKey(x, y, side, side + name), portrait_(account.shown, account.picture), side_(side), backing_(backing), text_(text) {
    copy_label(nde::printable(account.shown).c_str());
    labelsize(size);
  }

 protected:
  void draw() override {
    backing_.draw(x(), y(), w(), h());
    constexpr int kFrame = 4;
    const bool marked = Ntk::belowmouse() == this || Ntk::focus() == this;
    if (marked)  // a frame, as those pictures had it then
      N_Theme::fill_rounded(x(), y(), side_, side_, N_Relief::radius(RELIEF_RADIUS_PLANE) + kFrame, text_);
    const int sunk = value() ? 2 : 0;
    portrait_.draw(x() + kFrame + sunk, y() + kFrame + sunk, side_ - 2 * (kFrame + sunk));
    n_color(text_);
    n_font(labelfont(), labelsize());
    n_draw(nde::shortened(label(), w()).c_str(), x(), y() + side_, w(), h() - side_, NTK_ALIGN_CENTER, nullptr, 0);
  }

 private:
  const nde::Portrait portrait_;
  const int side_;
  const Backing &backing_;  // of the view
  const N_Color text_;
};

// Words on the ground. The toolkit's own keys have the colours of the theme,
// and white words on a white key can't be read.
class TextKey : public ScreenKey {
 public:
  enum class Kind { Quiet, Choice, Chosen };
  TextKey(int x, int y, int w, int h, Kind kind, const std::string &text, int size, const Backing &backing, N_Color ink)
      : ScreenKey(x, y, w, h), kind_(kind), backing_(backing), ink_(ink) {
    copy_label(text.c_str());
    labelsize(size);
  }

 protected:
  void draw() override {
    constexpr int kThick = 2, kInside = 12;
    const bool marked = Ntk::belowmouse() == this || Ntk::focus() == this;
    const bool full = kind_ == Kind::Chosen || (marked && !value());
    const double radius = N_Relief::radius(RELIEF_RADIUS_KEY);
    backing_.draw(x(), y(), w(), h());
    if (full) N_Theme::fill_rounded(x(), y(), w(), h(), radius, ink_);
    else if (marked || kind_ == Kind::Choice) N_Theme::line_rounded(x(), y(), w(), h(), radius, ink_, kThick);
    // The chosen one is always full, so a line inside shows the mark.
    if (full && marked && kind_ == Kind::Chosen) {
      n_color(backing_.colour);
      n_rectf(x() + kInside, y() + h() - 3 * kThick, w() - 2 * kInside, kThick);
    }
    n_color(full ? backing_.colour : ink_);
    n_font(labelfont(), labelsize());
    const int tick = kind_ == Kind::Chosen ? h() / 3 : 0;  // others are full too, under the mouse
    const int room = w() - 2 * kInside - (tick > 0 ? tick + kInside : 0);
    n_draw(nde::shortened(label(), room).c_str(), x() + kInside, y(), room, h(), NTK_ALIGN_LEFT, nullptr, 0);
    if (tick > 0) {
      const int right = x() + w() - kInside, middle = y() + h() / 2;
      n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, kThick);
      n_line(right - tick, middle, right - tick * 2 / 3, middle + tick / 3, right, middle - tick / 3);
      n_line_style(0);
    }
  }

 private:
  const Kind kind_;
  const Backing &backing_;
  const N_Color ink_;
};

class PortraitBox : public N_Widget {
 public:
  PortraitBox(int x, int y, int side, const Account &account) : N_Widget(x, y, side, side), portrait_(account.shown, account.picture) {}

 protected:
  void draw() override { portrait_.draw(x(), y(), w()); }

 private:
  const nde::Portrait portrait_;
};

enum class Sign { Back, Go, Power, Access };

// A round key with a sign that is drawn, as nobody knows which icons are there.
class RoundKey : public ScreenKey {
 public:
  RoundKey(int x, int y, int side, Sign sign, const Backing &backing, N_Color text, const char *tip)
      : ScreenKey(x, y, side, side), sign_(sign), backing_(backing), text_(text) {
    copy_tooltip(tip);
  }

 protected:
  void draw() override {
    const bool marked = Ntk::belowmouse() == this || Ntk::focus() == this;
    backing_.draw(x(), y(), w(), h());
    constexpr int kThick = 2;
    const bool full = marked && !value();
    if (full) N_Theme::fill_rounded(x(), y(), w(), h(), w() / 2.0, text_);
    else N_Theme::line_rounded(x(), y(), w(), h(), w() / 2.0, text_, kThick);
    n_color(full ? backing_.colour : text_);
    n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, std::max(2, w() / 16));
    const double cx = x() + w() / 2.0, cy = y() + h() / 2.0, r = w() / 4.5;
    const auto line = [](double x1, double y1, double x2, double y2) {
      n_begin_line();
      n_vertex(x1, y1);
      n_vertex(x2, y2);
      n_end_line();
    };
    const auto arc = [](double ax, double ay, double radius, double from, double to) {
      n_begin_line();
      n_arc(ax, ay, radius, from, to);
      n_end_line();
    };
    switch (sign_) {
      case Sign::Back:
      case Sign::Go: {
        const double to = sign_ == Sign::Back ? -1 : 1;
        line(cx - to * r, cy, cx + to * r, cy);
        line(cx + to * r, cy, cx + to * r * 0.2, cy - r * 0.8);
        line(cx + to * r, cy, cx + to * r * 0.2, cy + r * 0.8);
        break;
      }
      case Sign::Power:
        arc(cx, cy, r, 130, 410);
        line(cx, cy - r * 1.2, cx, cy - r * 0.1);
        break;
      case Sign::Access:  // a person with open arms
        n_begin_polygon();
        n_circle(cx, cy - r * 1.05, r * 0.28);
        n_end_polygon();
        line(cx - r, cy - r * 0.4, cx + r, cy - r * 0.4);
        line(cx, cy - r * 0.4, cx, cy + r * 0.3);
        line(cx, cy + r * 0.3, cx - r * 0.6, cy + r * 1.2);
        line(cx, cy + r * 0.3, cx + r * 0.6, cy + r * 1.2);
        break;
    }
    n_line_style(0);
  }

 private:
  const Sign sign_;
  const Backing &backing_;  // of the view
  const N_Color text_;
};

// White with a shadow, which can be read on any picture.
void draw_on_picture(const std::string &text, int x, int y, int w, int h, int size) {
  n_font(NTK_HELVETICA, size);
  const int off = std::max(1, size / 48);
  n_color(NTK_BLACK);
  n_draw(text.c_str(), x + off, y + off, w, h, NTK_ALIGN_RIGHT, nullptr, 0);
  n_color(NTK_WHITE);
  n_draw(text.c_str(), x, y, w, h, NTK_ALIGN_RIGHT, nullptr, 0);
}

// The usual question isn't worth a line of its own.
bool is_usual(const std::string &prompt) {
  std::string word = nde::plain(prompt);
  while (!word.empty() && (word.back() == ' ' || word.back() == ':')) word.pop_back();
  return word.empty() || word == "password" || word == nde::plain(_("Password"));
}

std::string time_text(const char *format) {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  std::array<char, 128> text{};
  if (!localtime_r(&now, &local)) return {};
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"  // the format is a translation
  const std::size_t length = std::strftime(text.data(), text.size(), format, &local);
#pragma GCC diagnostic pop
  std::string out(text.data(), length);
  if (const auto gap = out.find("  "); gap != std::string::npos) out.erase(gap, 1);  // "%e" of a day below ten
  return out;
}

}  // namespace

void Backing::draw(int at_x, int at_y, int w, int h) const {
  if (picture) picture->draw_part(at_x, at_y, w, h, at_x - x, at_y - y);
  else n_rectf(at_x, at_y, w, h, colour);
}

LoginView::LoginView(int w, int h, Place place, Handlers handlers, bool locked)
    : N_Group(0, 0, w, h), place_(place), handlers_(std::move(handlers)), locked_(locked) {
  n_register_images();  // only PNG and JPEG get that far: see good_picture()
  end();
  box(NTK_NO_BOX);
}

LoginView::~LoginView() {
  Ntk::remove_timeout(on_minute, this);
  Ntk::remove_timeout(on_curtain, this);
  stop_lifting();
}

void LoginView::set_people(std::vector<Account> accounts, std::vector<Session> sessions, const std::string &last) {
  accounts_ = std::move(accounts);
  sessions_ = std::move(sessions);
  const auto it = std::ranges::find(accounts_, last, &Account::name);
  chosen_ = it == accounts_.end() ? 0 : static_cast<std::size_t>(it - accounts_.begin());
  take_look();
  show_curtain();
}

void LoginView::set_power(std::vector<PowerKey> keys) {
  power_ = std::move(keys);
  if (page_ != Page::Nothing) fill();
}

void LoginView::set_place(int w, int h, Place place) {
  place_ = place;
  size(w, h);
  fill();
}

void LoginView::take_look() {
  if (chosen_ >= accounts_.size()) return;
  std::istringstream words(look_of_words(accounts_[chosen_].look));
  // Without the style: its file could be one of the user's.
  nde::Look look;
  std::string ground, pattern, blurred;
  nde::WallpaperStyle style;
  words >> look.theme >> look.accent >> look.corners >> ground >> pattern >> style.fit >> blurred;
  nde::use_look(look);
  ground_ = nde::hue_by_name(ground).value_or(nde::Hue::Blue);
  style.hue = ground_;
  style.pattern = nde::pattern_by_name(pattern).value_or(style.pattern);
  if (const std::string &file = accounts_[chosen_].wallpaper; !file.empty() && nde::good_picture(file.c_str(), nde::kLargestWallpaper)) style.picture = file;
  style_ = std::move(style);
  blurred_ = blurred != "no";
}

void LoginView::show_page(Page page) {
  page_ = page;
  panel_ = Panel::Closed;
  options_ = false;
  fill();
  curtain_later();
}

void LoginView::curtain_later() {
  Ntk::remove_timeout(on_curtain, this);
  if (page_ != Page::Curtain && page_ != Page::Nothing && !accepted_) Ntk::add_timeout(kCurtainAgain, on_curtain, this);
}

// Up it goes, and what is below is there already.
void LoginView::open_curtain() {
  if (!N_Relief::reduced_motion()) lifted_ = n_create_offscreen(place_.w, place_.h);
  if (lifted_) {
    n_begin_offscreen(lifted_);
    draw_curtain(0, 0);
    n_end_offscreen();
    lifting_since_ = std::chrono::steady_clock::now();
    Ntk::add_timeout(kRefresh, on_lift, this);
  }
  if (locked_ || accounts_.size() == 1) choose(0);
  else show_page(Page::People);
}

void LoginView::lift() {
  if (std::chrono::steady_clock::now() - lifting_since_ >= kLifting) stop_lifting();
  else Ntk::repeat_timeout(kRefresh, on_lift, this);
  redraw();
}

void LoginView::on_lift(void *self) { static_cast<LoginView *>(self)->lift(); }

void LoginView::stop_lifting() {
  Ntk::remove_timeout(on_lift, this);
  if (lifted_) n_delete_offscreen(lifted_);
  lifted_ = {};
}

void LoginView::show_curtain() {
  Ntk::remove_timeout(on_curtain, this);
  if (page_ == Page::Curtain || accepted_) return;
  if (page_ == Page::Password) handlers_.cancel();
  stop_lifting();
  show_page(Page::Curtain);
}

void LoginView::on_curtain(void *self) { static_cast<LoginView *>(self)->show_curtain(); }

void LoginView::on_minute(void *data) {
  auto *self = static_cast<LoginView *>(data);
  if (self->page_ != Page::Curtain) return;
  constexpr int kMinute = 60;
  Ntk::repeat_timeout(kMinute - static_cast<int>(std::time(nullptr) % kMinute), on_minute, self);
  self->redraw();
}

// Only when they are others: reading a picture takes its time.
void LoginView::prepare_pictures() {
  const bool wanted = !contrast_ && (!style_.picture.empty() || style_.pattern != nde::Pattern::Plain);
  const std::pair now(style_, blurred_);
  if (wanted && (made_ != now || !wallpaper_ || wallpaper_->outdated() || made_w_ != place_.w || made_h_ != place_.h)) {
    constexpr double kDarker = 0.35;  // white words can be read then on a white picture too, as they are large
    wallpaper_ = std::make_unique<nde::Wallpaper>();
    wallpaper_->prepare(style_, place_.w, place_.h);
    soft_ = std::make_unique<nde::Wallpaper>();
    soft_->prepare(style_, place_.w, place_.h);
    soft_->soften(blurred_, kDarker);
    made_ = now;
    made_w_ = place_.w;
    made_h_ = place_.h;
  }
  constexpr uchar kDark = 0x20;
  backing_ = {.picture = wanted ? soft_.get() : nullptr, .x = place_.x, .y = place_.y,
              .colour = wanted ? n_rgb_color(kDark) : ground_of(ground_, contrast_)};
}

void LoginView::fill() {
  N_Group *const before = N_Group::current();
  std::string typed = field_ && !waiting_ ? field_->value() : "";
  field_ = nullptr;
  go_ = nullptr;
  told_ = caps_ = nullptr;
  for (int i = children() - 1; i >= 0; --i) {  // later: one of them may have called us
    N_Widget *old = child(i);
    remove(old);
    Ntk::delete_widget(old);
  }
  prepare_pictures();
  const bool on_plain = contrast_ || ground_ == nde::Hue::Plain;
  text_ = backing_.picture ? NTK_WHITE : on_plain ? N_Relief::rgb(RELIEF_TEXT) : nde::info(ground_).dark_text && !N_Relief::is_dark() ? NTK_BLACK : NTK_WHITE;
  color(backing_.colour);
  begin();
  switch (page_) {
    case Page::Nothing: break;
    case Page::Curtain:
      Ntk::remove_timeout(on_minute, this);
      Ntk::add_timeout(0, on_minute, this);
      break;
    case Page::People: fill_people(); break;
    case Page::Password: fill_password(); break;
  }
  if (page_ == Page::People || page_ == Page::Password) fill_corners();
  end();
  N_Group::current(before);
  if (field_) {
    field_->value(typed.c_str());
    if (!waiting_) field_->take_focus();
  }
  wipe(typed);
  redraw();
}

void LoginView::draw() {
  if ((damage() & ~NTK_DAMAGE_CHILD) != 0) {
    n_rectf(x(), y(), w(), h(), color());
    if (page_ == Page::Curtain) draw_curtain(place_.x, place_.y);
    else backing_.draw(place_.x, place_.y, place_.w, place_.h);
  }
  draw_children();
  if (!lifted_) return;
  const double part = std::min(1.0, std::chrono::duration<double>(std::chrono::steady_clock::now() - lifting_since_) / kLifting);
  n_push_clip(place_.x, place_.y, place_.w, place_.h);
  n_copy_offscreen(place_.x, place_.y - static_cast<int>(part * part * place_.h), place_.w, place_.h, lifted_, 0, 0);
  n_pop_clip();
}

// The time at the right end below, and the date under it.
void LoginView::draw_curtain(int x, int y) const {
  if (backing_.picture) wallpaper_->draw(x, y, place_.w, place_.h);
  else n_rectf(x, y, place_.w, place_.h, backing_.colour);
  constexpr int kTime = 120, kDate = 48;
  const int below = y + place_.h - s(kEdge), left = x + s(kEdge), width = place_.w - 2 * s(kEdge);
  // TRANSLATORS: the date with the year on the locked screen, for strftime()
  // xgettext:no-c-format
  draw_on_picture(time_text(_("%A, %B %e, %Y")), left, below - s(kDate), width, s(kDate), s(30));
  // TRANSLATORS: the time on the locked screen, for strftime()
  // xgettext:no-c-format
  draw_on_picture(time_text(_("%H:%M")), left, below - s(kDate + kTime), width, s(kTime), s(110));
}

N_Box *LoginView::add_text(int x, int y, int w, int h, const std::string &text, int size, bool bold) {
  auto *box = new N_Box(x, y, w, h);
  box->copy_label(text.c_str());
  box->labelsize(size);
  box->labelfont(bold ? NTK_HELVETICA_BOLD : NTK_HELVETICA);
  box->labelcolor(text_);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  return box;
}

void LoginView::fill_people() {
  if (accounts_.empty()) {
    N_Box *text = add_text(place_.x, place_.y, place_.w, place_.h, _("There is nobody who could log in here."), s(24));
    text->align(NTK_ALIGN_CENTER | NTK_ALIGN_INSIDE);
    return;
  }
  // As many beside each other as there is room for, and smaller when there are many.
  int side = s(kPicture), columns = 1, rows = 1;
  const int count = static_cast<int>(accounts_.size()), room_w = place_.w - 2 * s(kEdge), room_h = place_.h - 2 * s(kEdge + kCorner);
  for (constexpr int kLeast = 64; side > kLeast; side = side * 4 / 5) {
    columns = std::clamp((room_w + s(kGap)) / (side + s(kGap)), 1, count);
    rows = (count + columns - 1) / columns;
    if (rows * (side + s(kName + kGap / 2)) <= room_h) break;
  }
  const int cell_w = side + s(kGap), cell_h = side + s(kName + kGap / 2);
  const int top = place_.y + (place_.h - rows * cell_h) / 2;
  for (int i = 0; i < count; ++i) {
    const int row = i / columns, in_row = std::min(columns, count - row * columns);
    const int left = place_.x + (place_.w - in_row * cell_w + s(kGap)) / 2;
    const auto at = static_cast<std::size_t>(i);
    auto *key = new PersonKey(left + (i % columns) * cell_w, top + row * cell_h, side, s(kName), accounts_[at], backing_, text_, s(18));
    key->on([this, at] { choose(at); });
    if (at == chosen_) key->take_focus();
  }
}

void LoginView::fill_password() {
  const Account &account = accounts_[chosen_];
  const int side = s(kPicture), beside = s(kGap * 3 / 4), width = s(kField + kLine + 12);
  const int left = place_.x + (place_.w - side - beside - width) / 2, top = place_.y + (place_.h - side) / 2;
  auto *back = new RoundKey(std::max(place_.x + s(8), left - s(kCorner + 36)), top + (side - s(kCorner)) / 2, s(kCorner), Sign::Back, backing_, text_, _("Back"));
  back->on([this] { go_back(); });
  new PortraitBox(left, top, side, account);
  const int x = left + side + beside;
  int y = top + s(20);
  n_font(NTK_HELVETICA, s(30));  // to measure it
  add_text(x, y, width, s(48), nde::shortened(nde::printable(account.shown), width), s(30));
  y += s(52);
  field_ = plain_ ? new N_Input(x, y, s(kField), s(kLine)) : new N_Secret_Input(x, y, s(kField), s(kLine));
  field_->textsize(s(18));
  constexpr int kLongest = 500;  // PAM takes 512 bytes, with the end
  field_->maximum_size(kLongest);
  field_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  field_->on([this] { send(); });
  go_ = new N_Button(x + s(kField + 8), y, s(kLine), s(kLine), "→");
  go_->labelsize(s(20));
  N_Relief::style(go_, RELIEF_STYLE_PRIMARY);
  go_->copy_tooltip(_("Log in"));
  go_->on([this] { send(); });
  if (waiting_) {
    field_->deactivate();
    if (asked_ || message_.empty()) go_->deactivate();  // else: to try it again
  }
  y += s(kLine + 8);
  std::string text = message_;
  if (!waiting_ && !is_usual(prompt_)) text = nde::printable(prompt_) + (text.empty() ? "" : "\n" + text);
  told_ = add_text(x, y, width, s(44), text, s(15));
  told_->align(NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  caps_ = add_text(x, y + s(44), width, s(22), _("Caps Lock is on"), s(15), true);
  show_caps();
  if (locked_ && handlers_.switch_user) add_switch_key(x, y + s(70));
  if (locked_ || sessions_.size() < 2) return;
  auto *options = new TextKey(x, y + s(70), s(180), s(32), TextKey::Kind::Quiet, _("Sign-in options"), s(15), backing_, text_);
  options->on([this] {
    options_ = !options_;
    fill();
  });
  if (!options_) return;
  int below = y + s(110);
  for (const Session &one : sessions_) {
    if (below + s(36) > place_.y + place_.h) break;
    auto *key = new TextKey(x, below, s(kField), s(36), one.id == session_ ? TextKey::Kind::Chosen : TextKey::Kind::Choice,
                            nde::printable(one.name), s(15), backing_, text_);
    key->on([this, id = one.id] {
      session_ = id;
      options_ = false;
      fill();
    });
    below += s(42);
  }
}

void LoginView::add_switch_key(int x, int y) {
  auto *key = new TextKey(x, y, s(180), s(32), TextKey::Kind::Quiet, _("Switch user"), s(15), backing_, text_);
  key->on([this] { handlers_.switch_user(); });
}

void LoginView::fill_corners() {
  const int side = s(kCorner), y = place_.y + place_.h - s(kEdge) - side;
  const auto toggle = [this](Panel panel) {
    return [this, panel] {
      panel_ = panel_ == panel ? Panel::Closed : panel;
      fill();
    };
  };
  const int left = place_.x + s(kEdge), right = place_.x + place_.w - s(kEdge) - side;
  (new RoundKey(left, y, side, Sign::Access, backing_, text_, _("Ease of access")))->on(toggle(Panel::Access));
  if (!power_.empty()) (new RoundKey(right, y, side, Sign::Power, backing_, text_, _("Power")))->on(toggle(Panel::Power));
  if (panel_ == Panel::Power) add_panel(right + side, y, power_);
  if (panel_ == Panel::Access)
    add_panel(left, y, {{contrast_ ? _("Usual colours") : _("High contrast"), [this] {
                           contrast_ = !contrast_;
                           N_Relief::high_contrast(contrast_);
                         }},
                        {large_ ? _("Usual size") : _("Larger"), [this] { large_ = !large_; }}});
}

// Above the key that opens it; at its right end when that is where the screen ends.
void LoginView::add_panel(int x, int below, const std::vector<PowerKey> &keys) {
  const int width = s(200), line = s(40), inset = s(6), height = static_cast<int>(keys.size()) * line + 2 * inset;
  if (x + width > place_.x + place_.w) x -= width;
  int y = below - s(12) - height;
  auto *plane = new N_Box(NTK_UP_BOX, x, y, width, height, nullptr);
  plane->color(N_Relief::color(RELIEF_PLANE));
  y += inset;
  for (const PowerKey &one : keys) {
    auto *key = new N_Button(x + inset, y, width - 2 * inset, line);
    N_Relief::style(key, RELIEF_STYLE_QUIET);
    key->copy_label(one.name.c_str());
    key->labelsize(s(16));
    key->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    key->on([this, press = one.press] {
      panel_ = Panel::Closed;
      press();
      fill();
    });
    y += line;
  }
}

void LoginView::choose(std::size_t account) {
  if (account >= accounts_.size()) return;
  chosen_ = account;
  session_ = accounts_[account].session;
  take_look();
  message_.clear();
  wait();
  show_page(Page::Password);
  asked_ = false;
  handlers_.login(accounts_[account].name);
}

void LoginView::go_back() {
  handlers_.cancel();
  show_page(!locked_ && accounts_.size() > 1 ? Page::People : Page::Curtain);
}

void LoginView::wait() {
  waiting_ = true;
  plain_ = false;
  prompt_.clear();
  if (field_) field_->value("");
}

void LoginView::send() {
  if (page_ != Page::Password) return;
  if (waiting_) {  // the last try has ended, and this one is a new one
    if (!asked_ && !message_.empty()) choose(chosen_);
    return;
  }
  std::string text = field_->value();
  message_.clear();
  wait();
  fill();
  handlers_.answer(text);
  wipe(text);
}

void LoginView::ask(const std::string &prompt, bool secret) {
  asked_ = true;
  waiting_ = false;
  plain_ = !secret;
  prompt_ = prompt;
  fill();
}

void LoginView::say(const std::string &text) {
  message_ = text;
  if (page_ == Page::Password) fill();
}

void LoginView::hear(const Message &message) {
  if (page_ != Page::Password) return;  // for somebody who isn't chosen any more
  if (message.kind == kAskSecret || message.kind == kAskPlain) return ask(message.text, message.kind == kAskSecret);
  if (message.kind == kInfo || message.kind == kError) return say(nde::printable(message.text));
  if (message.kind == kAccepted) {
    wait();
    accepted_ = true;
    curtain_later();
    message_ = _("Welcome");
    fill();
    handlers_.let_in(session_);
  } else if (message.kind == kRefused) {
    const bool again = asked_;
    wait();
    if (message_.empty()) message_ = again ? _("That was wrong. Try again.") : _("This doesn't work now.");
    asked_ = false;
    fill();
    // Without a question it would be refused at once, again and again.
    if (again) handlers_.login(accounts_[chosen_].name);
  }
}

void LoginView::show_caps() {
  if (!caps_) return;
  (Ntk::event_state() & NTK_CAPS_LOCK) != 0 ? caps_->show() : caps_->hide();
}

int LoginView::handle(int event) {
  if (event == NTK_KEYBOARD || event == NTK_SHORTCUT || event == NTK_KEYUP || event == NTK_PUSH) {
    show_caps();
    curtain_later();
  }
  if (page_ == Page::Curtain && (event == NTK_KEYBOARD || event == NTK_SHORTCUT || event == NTK_PUSH)) {
    if (event == NTK_PUSH || Ntk::event_key() != NTK_Escape) open_curtain();  // Escape leads here, not away from it
    return 1;
  }
  if (event == NTK_FOCUS && page_ == Page::Curtain) return 1;  // for the key that opens it
  if ((event == NTK_KEYBOARD || event == NTK_SHORTCUT) && Ntk::event_key() == NTK_Escape) {
    if (panel_ != Panel::Closed || options_) {
      panel_ = Panel::Closed;
      options_ = false;
      fill();
    } else if (page_ == Page::Password) {
      go_back();
    }
    return 1;
  }
  const int used = N_Group::handle(event);
  // A click beside an open panel closes it.
  if (event == NTK_PUSH && !used && panel_ != Panel::Closed) {
    panel_ = Panel::Closed;
    fill();
    return 1;
  }
  return used;
}

}  // namespace nexo
