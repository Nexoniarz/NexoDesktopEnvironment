// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "popup.hpp"

// clang-format off: the X headers need NTK's first
#include <NTK/Ntk.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Motion.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/extensions/shape.h>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kWidth = 380;
constexpr int kPad = 16;
constexpr int kIcon = 44;
constexpr int kClose = 26;
constexpr int kLight = 6;
constexpr int kSpace = 8;
constexpr int kKeysPerRow = 2;
constexpr int kSlide = 48;           // how far to the right it starts
constexpr double kMotion = 0.16;     // seconds
constexpr double kFrame = 1.0 / 60;
constexpr int kLinesClosed = 2, kLinesOpen = 10;

double now() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// "@" and "&" mean something in NTK's labels.
std::string label_text(const std::string &text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '@' || ch == '&') out += ch;
    out += ch;
  }
  return out;
}

int line_height(Relief_Type type, N_Font font) {
  n_font(font, N_Relief::type(type).size);
  return n_height();
}

// `text` cut to `lines` lines of `width`, and the height it needs.
std::pair<std::string, int> fit(const std::string &text, Relief_Type type, N_Font font, int width,
                                int lines) {
  if (text.empty()) return {"", 0};
  const int limit = line_height(type, font) * lines;
  const auto height = [&](const std::string &s) {
    int w = width, h = 0;
    n_measure(s.c_str(), w, h, 0);
    return w > width ? limit + 1 : h;  // a word that is too long doesn't wrap
  };
  std::string cut = shorten(text, [&](const std::string &s) { return height(s) <= limit; });
  const int h = std::min(height(cut), limit);
  return {std::move(cut), h};
}

}  // namespace

Popup::Popup(Notification n, const Handlers &handlers)
    : N_Shell_Window(kWidth, 100), n_(std::move(n)), handlers_(handlers) {
  layer(OVERLAY);
  edges(EDGE_TOP | EDGE_RIGHT);
  keyboard(KEYBOARD_NEVER);
  int x = 0, y = 0;
  Ntk::get_mouse(x, y);
  screen(Ntk::screen_num(x, y));
  end();
  rebuild();
}

Popup::~Popup() {
  Ntk::remove_timeout(on_motion, this);
  if (file_) file_->release();
}

void Popup::replace(Notification n) {
  const std::uint32_t id = n_.id;
  n_ = std::move(n);
  n_.id = id;
  expanded_ = expanded_ && !n_.actions.empty();
  rebuild();
}

void Popup::rebuild() {
  // Keys can't be deleted while one of them calls us; NTK does it later.
  for (N_Button *key : keys_) {
    key->hide();
    Ntk::delete_widget(key);
  }
  keys_.clear();
  load_picture();
  copy_label(n_.title.c_str());  // what screen readers say

  begin();
  if (!close_) {
    close_ = new N_Button(0, 0, kClose, kClose, "\u00d7");
    close_->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
    close_->visible_focus(0);
    close_->copy_tooltip(_("Close"));
    N_Relief::style(close_, RELIEF_STYLE_QUIET);
    close_->on([this] { handlers_.dismiss(*this); });
  }
  const auto add_key = [this](const std::string &text, Relief_Style style) {
    auto *key = new N_Button(0, 0, 10, 10);
    key->copy_label(label_text(text).c_str());
    key->visible_focus(0);
    N_Relief::style(key, style);
    keys_.push_back(key);
    return key;
  };
  if (!n_.actions.empty() && handlers_.can_open(*this))
    add_key(_("Open"), RELIEF_STYLE_PRIMARY)->on([this] { handlers_.open(*this); });
  for (const Action &action : n_.actions)
    add_key(action.label, RELIEF_STYLE_KEY)->on([this, key = action.key] {
      handlers_.act(*this, key);
    });
  end();
  resizable(nullptr);
  arrange();
  if (!moving_ || !shown()) {
    size(w(), height_to_);
  }
  if (shown()) {
    start_motion();
    redraw();
  }
}

void Popup::load_picture() {
  icon_ = nullptr;
  picture_.reset();
  if (file_) file_->release();
  file_ = nullptr;
  if (!n_.picture.pixels.empty()) {
    const Picture &p = n_.picture;
    picture_ = std::make_unique<N_RGB_Image>(p.pixels.data(), p.width, p.height, p.channels);
    icon_ = picture_.get();
  } else if (const std::string path = local_path(n_.icon); !path.empty()) {
    file_ = N_Shared_Image::get(path.c_str());
    icon_ = file_;
  } else {
    for (const std::string &name : {n_.icon, n_.desktop_entry})
      if (!icon_ && !name.empty()) icon_ = N_Icon::get(name.c_str(), kIcon);
    return;  // has the right size already
  }
  if (icon_ && (icon_->w() < 1 || icon_->h() < 1)) icon_ = nullptr;
  if (icon_) icon_->scale(kIcon, kIcon, 1, 1);
}

void Popup::arrange() {
  n_open_display();
  text_x_ = icon_ ? kPad + kIcon + kPad - 2 : kPad;
  text_width_ = kWidth - text_x_ - kPad;
  int y = kPad - 2;
  close_->position(kWidth - kClose - kSpace, kSpace);

  // The program's name and its light are on the first line, next to the key
  // that closes.
  y += line_height(RELIEF_TYPE_CAPTION, NTK_HELVETICA) + 4;
  const auto title = fit(n_.title, RELIEF_TYPE_STRONG, NTK_HELVETICA_BOLD, text_width_,
                         expanded_ ? 3 : 1);
  title_ = {title.first, y, title.second};
  y += title.second + (title.second ? 2 : 0);
  const auto body = fit(n_.body, RELIEF_TYPE_BODY, NTK_HELVETICA, text_width_,
                        expanded_ ? kLinesOpen : kLinesClosed);
  body_ = {body.first, y, body.second};
  y += body.second;
  if (icon_) y = std::max(y, kPad + kIcon);
  y += kPad;

  const int height = N_Relief::size(RELIEF_CONTROL_SMALL);
  const int width = (kWidth - 2 * kPad - (kKeysPerRow - 1) * kSpace) / kKeysPerRow;
  const auto count = static_cast<int>(keys_.size());
  for (int i = 0; i < count; ++i) {
    const int row = i / kKeysPerRow, column = i % kKeysPerRow;
    const bool alone = i == count - 1 && column == 0;  // the last one takes the row
    keys_[static_cast<std::size_t>(i)]->resize(
        kPad + column * (width + kSpace), y + row * (height + kSpace),
        alone ? kWidth - 2 * kPad : width, height);
    if (expanded_) keys_[static_cast<std::size_t>(i)]->show();
    else keys_[static_cast<std::size_t>(i)]->hide();
  }
  if (expanded_ && count > 0)
    y += (count + kKeysPerRow - 1) / kKeysPerRow * (height + kSpace) - kSpace + kPad;
  height_from_ = h();
  height_to_ = y;
}

void Popup::appear() {
  sliding_ = !N_Motion::reduced();
  size(w(), height_to_);
  height_from_ = height_to_;
  motion_start_ = now();
  handlers_.moved();
  show();
  round_corners();
  start_motion();
}

double Popup::progress() const {
  if (!moving_) return 1;
  const double t = std::clamp((now() - motion_start_) / kMotion, 0.0, 1.0);
  return 1 - std::pow(1 - t, 3);  // quick at first, then it settles
}

int Popup::slide() const {
  return sliding_ ? static_cast<int>(std::lround((1 - progress()) * kSlide)) : 0;
}

void Popup::start_motion() {
  Ntk::remove_timeout(on_motion, this);
  moving_ = !N_Motion::reduced();
  motion_start_ = now();
  on_motion(this);
}

void Popup::on_motion(void *data) {
  auto *self = static_cast<Popup *>(data);
  const double t = self->progress();
  const int height = self->height_from_ +
                     static_cast<int>(std::lround(t * (self->height_to_ - self->height_from_)));
  if (height != self->h()) {
    self->size(self->w(), height);
    self->round_corners();
    self->redraw();
  }
  if (t < 1) {
    Ntk::repeat_timeout(kFrame, on_motion, data);
  } else {
    self->moving_ = self->sliding_ = false;
  }
  self->handlers_.moved();
}

void Popup::expand() {
  expanded_ = true;
  arrange();
  start_motion();
  redraw();
  handlers_.attention(*this, true);
}

void Popup::round_corners() {
  if (!shown()) return;
  // In real pixels: NTK's are larger on a scaled screen.
  const double scale = Ntk::screen_scale(screen_num());
  const int width = static_cast<int>(std::lround(w() * scale));
  const int height = static_cast<int>(std::lround(h() * scale));
  const int radius = std::min(
      static_cast<int>(std::lround(N_Relief::radius(RELIEF_RADIUS_PLANE) * scale)), height / 2);
  std::vector<XRectangle> rects;
  const auto add = [&rects](int x, int y, int rw, int rh) {
    rects.push_back({static_cast<short>(x), static_cast<short>(y),
                     static_cast<unsigned short>(rw), static_cast<unsigned short>(rh)});
  };
  for (int row = 0; row < radius; ++row) {
    const double dy = radius - row - 0.5;
    const int inset =
        radius - static_cast<int>(std::lround(std::sqrt(radius * radius - dy * dy)));
    add(inset, row, width - 2 * inset, 1);
    add(inset, height - 1 - row, width - 2 * inset, 1);
  }
  add(0, radius, width, height - 2 * radius);
  XShapeCombineRectangles(n_display, n_xid(this), ShapeBounding, 0, 0, rects.data(),
                          static_cast<int>(rects.size()), ShapeSet, Unsorted);
}

int Popup::handle(int event) {
  switch (event) {
    case NTK_ENTER:
    case NTK_LEAVE:
      N_Shell_Window::handle(event);
      inside_ = event == NTK_ENTER;
      handlers_.attention(*this, busy());
      return 1;
    default: break;
  }
  if (N_Shell_Window::handle(event)) return 1;  // one of the keys
  if (event == NTK_PUSH) return 1;
  if (event != NTK_RELEASE) return 0;
  if (!Ntk::event_inside(0, 0, w(), h())) return 1;  // the user thought better of it
  if (Ntk::event_button() != NTK_LEFT_MOUSE) handlers_.dismiss(*this);
  else if (!n_.actions.empty() && !expanded_) expand();
  else handlers_.open(*this);
  return 1;
}

void Popup::draw() {
  if (!(damage() & ~NTK_DAMAGE_CHILD)) return draw_children();

  const int radius = N_Relief::radius(RELIEF_RADIUS_PLANE);
  n_rectf(0, 0, w(), h(), N_Relief::color(RELIEF_PLANE));
  n_color(N_Relief::color(RELIEF_KEY_EDGE));
  n_rounded_rect(0, 0, w(), h(), radius);

  if (icon_)
    icon_->draw(kPad + (kIcon - icon_->w()) / 2, kPad + (kIcon - icon_->h()) / 2);

  // The light: colour only where it means something.
  const int caption = line_height(RELIEF_TYPE_CAPTION, NTK_HELVETICA);
  const int top = kPad - 2;
  n_color(N_Relief::color(n_.urgency == Urgency::Critical ? RELIEF_DANGER : RELIEF_ACCENT));
  n_pie(text_x_, top + (caption - kLight) / 2, kLight, kLight, 0, 360);

  constexpr N_Align kText = NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
  n_color(N_Relief::color(RELIEF_TEXT_MUTED));
  const int name_x = text_x_ + kLight + kSpace;
  n_draw(n_.app_name.c_str(), name_x, top, close_->x() - kSpace - name_x, caption,
         kText | NTK_ALIGN_CLIP, nullptr, 0);

  n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_STRONG).size);
  n_color(N_Relief::color(RELIEF_TEXT));
  n_draw(title_.text.c_str(), text_x_, title_.y, text_width_, title_.h, kText | NTK_ALIGN_WRAP,
         nullptr, 0);
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
  n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
  n_draw(body_.text.c_str(), text_x_, body_.y, text_width_, body_.h, kText | NTK_ALIGN_WRAP,
         nullptr, 0);

  // A small arrow says that a click opens it.
  if (!n_.actions.empty() && !expanded_) {
    const int size = 4, x = w() - kPad - size, y = h() - kPad + 2;
    n_color(N_Relief::color(RELIEF_TEXT_MUTED));
    n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, 2);
    n_line(x - size, y - size, x, y, x + size, y - size);
    n_line_style(0);
  }
  draw_children();
}

}  // namespace nde
