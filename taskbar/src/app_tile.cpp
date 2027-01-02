// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "app_tile.hpp"

#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

#include "icons.hpp"
#include "look.hpp"
#include "text.hpp"
#include "window_pictures.hpp"

namespace nde {

namespace {

constexpr int kSignIcon = 14, kSmallSignIcon = 10;
constexpr int kLip = 3;  // of a key, below its face
constexpr int kInset = 12;  // of the name on a tile
constexpr int kLineEdge = 10, kBesideIcon = 12;  // in a line of the list

// Darker below, where the name is.
void shade(IconPixels &picture, double scale) {
  constexpr double kShade = 48, kDarkest = 0.3;
  const int all = std::min(static_cast<int>(kShade * scale), picture.height);
  const auto line = static_cast<std::size_t>(picture.width) * 4;
  for (int row = 0; row < all; ++row) {
    const double light = 1 - (1 - kDarkest) * std::min(2.0 * row / all, 1.0);
    unsigned char *pixels = picture.pixels.data() + static_cast<std::size_t>(picture.height - all + row) * line;
    for (std::size_t i = 0; i < line; ++i)
      if (i % 4 != 3) pixels[i] = static_cast<unsigned char>(pixels[i] * light);
  }
}

}  // namespace

AppTile::AppTile(const App &app, bool line, const Backdrop &behind)
    : N_Button(0, 0, 10, 10), id(app.id), name_(app.name), comment_(printable(app.comment)), icon_name_(app.icon), line_(line), behind_(behind) {
  N_Relief::style(this, line ? RELIEF_STYLE_QUIET : RELIEF_STYLE_KEY);
  tell();
}

void AppTile::resize(int x, int y, int w, int h) {
  const bool other = w != this->w() || h != this->h();
  N_Button::resize(x, y, w, h);
  if (other) tell();
}

void AppTile::tell() {
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  const auto fits = [](const std::string &text, int room) { return n_width(text.c_str()) <= room; };
  const int room = line_ ? w() - 2 * kLineEdge - size_ - kBesideIcon : w() - 2 * kInset;
  const bool name_seen = (line_ || text_height() > 0) && fits(name_, room);
  const bool comment_seen = comment_.empty() || (line_ && fits(comment_, room));
  std::string text = name_seen ? "" : name_;
  if (!comment_seen) text += (text.empty() ? "" : "\n") + comment_;
  if (text.empty()) tooltip(nullptr);
  else copy_tooltip(text.c_str());
}

void AppTile::hue(Hue hue) {
  if (hue == Hue::Plain) return;  // a plain key
  color(static_cast<N_Color>(info(hue).rgb << 8));
  text_ = info(hue).dark_text ? NTK_BLACK : NTK_WHITE;
}

void AppTile::icon_size(int size) {
  size_ = size;
  icon_ = find_icon(icon_name_, size);
  if (!icon_) icon_ = generic_icon(size);
}

void AppTile::picture(const IconPixels &whole, double scale) {
  if (whole.pixels.empty() || w() <= 0 || h() <= 0) return;
  const double part = std::min(static_cast<double>(whole.width) / w(), static_cast<double>(whole.height) / h());
  const int wide = std::clamp(static_cast<int>(w() * part), 1, whole.width);
  const int high = std::clamp(static_cast<int>(h() * part), 1, whole.height);
  const auto line = static_cast<std::size_t>(whole.width) * 4;
  const std::size_t from = static_cast<std::size_t>((whole.height - high) / 2) * line +
                           static_cast<std::size_t>((whole.width - wide) / 2) * 4;
  const N_RGB_Image cut(whole.pixels.data() + from, wide, high, 4, static_cast<int>(line));
  const std::unique_ptr<N_Image> small(cut.copy(static_cast<int>(w() * scale), static_cast<int>(h() * scale)));
  const auto *drawn = dynamic_cast<const N_RGB_Image *>(small.get());
  if (!drawn || drawn->d() != 4) return;
  IconPixels now{drawn->data_w(), drawn->data_h(), {}};
  const int step = drawn->ld() != 0 ? drawn->ld() : drawn->data_w() * 4;
  for (int row = 0; row < now.height; ++row)
    now.pixels.insert(now.pixels.end(), drawn->array + row * step, drawn->array + row * step + now.width * 4);
  if (text_height() > 0) shade(now, scale);
  round_corners(now, corner_of(h()) * scale);
  const N_RGB_Image borrowed(now.pixels.data(), now.width, now.height, 4);
  picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
  picture_->scale(w(), h(), 0, 1);
}

void AppTile::live(const std::optional<LiveText> &what) {
  if (what == live_) return;
  live_ = what;
  // For screen readers, which don't see what is drawn.
  copy_label(live_ ? (name_ + ": " + live_->title + " " + live_->text).c_str() : name_.c_str());
  labeltype(NTK_NO_LABEL);
  redraw();
}

void AppTile::editing(bool on) {
  editing_ = on;
  redraw();
}

void AppTile::lifted(bool on) {
  lifted_ = on;
  redraw();
}

// Smaller on a small tile, where they would hide the icon.
int AppTile::sign_side() const { return w() > kTileUnit ? 26 : 20; }
int AppTile::sign_edge() const { return w() > kTileUnit ? 5 : 2; }
int AppTile::sign_x() const { return x() + w() - sign_edge() - sign_side(); }
int AppTile::remove_y() const { return y() + sign_edge(); }
int AppTile::resize_y() const { return y() + h() - kLip - sign_edge() - sign_side(); }

AppTile::Sign AppTile::sign_at(int px, int py) const {
  if (px < sign_x() || px >= sign_x() + sign_side()) return Sign::Nowhere;
  if (py >= remove_y() && py < remove_y() + sign_side()) return Sign::Remove;
  if (py >= resize_y() && py < resize_y() + sign_side()) return Sign::Resize;
  return Sign::Nowhere;
}

int AppTile::handle(int event) {
  if ((event == NTK_PUSH || event == NTK_DRAG || event == NTK_RELEASE) && edited && edited(*this, event)) return 1;
  const int used = N_Button::handle(event);
  if (event == NTK_FOCUS && used && focused) focused(*this);
  return used;
}

void AppTile::draw() {
  if (!lifted_) behind_.draw(x(), y(), w(), h());
  const int sink = value() ? 2 : 0;  // a pressed key goes down with what is on it
  if (picture_) draw_picture(sink);
  else N_Button::draw();
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  n_color(picture_ ? NTK_WHITE : text_);
  constexpr N_Align kText = NTK_ALIGN_LEFT | NTK_ALIGN_CLIP | NTK_ALIGN_INSIDE;
  if (line_) {
    if (icon_) icon_->draw(x() + kLineEdge, y() + (h() - icon_->h()) / 2 + sink);
    const int left = x() + kLineEdge + size_ + kBesideIcon, room = x() + w() - left - kLineEdge, line = n_height();
    if (comment_.empty() || 2 * line > h()) {
      n_draw(shortened(name_, room).c_str(), left, y() + sink, room, h(), kText, nullptr, 0);
      return;
    }
    const int top = y() + (h() - 2 * line) / 2 + sink;
    n_draw(shortened(name_, room).c_str(), left, top, room, line, kText, nullptr, 0);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    n_draw(shortened(comment_, room).c_str(), left, top + line, room, line, kText, nullptr, 0);
    return;
  }
  const int text = text_height();
  const bool lives = live_ && !picture_ && h() > kTileUnit;
  if (lives) draw_live(sink);
  else if (icon_ && !picture_) icon_->draw(x() + (w() - icon_->w()) / 2, y() + (h() - text - icon_->h()) / 2 + sink);
  if (text > 0) {
    const int room = w() - 2 * kInset - (editing_ ? sign_side() : 0);
    n_draw(shortened(name_, room).c_str(), x() + kInset, y() + h() - text - 8 + sink, room, text, kText, nullptr, 0);
  }
  if (editing_) draw_signs();
}

void AppTile::draw_live(int sink) const {
  constexpr int kSmallIcon = 28, kLarge = 40, kGap = 6, kBadge = 22;
  const int room = w() - 2 * kInset, bottom = y() + h() - text_height() - 8;
  int at = y() + kInset + sink;
  N_Image *icon = live_->icon ? live_->icon : find_icon(icon_name_, kSmallIcon);
  if (!icon) icon = generic_icon(kSmallIcon);
  icon->draw(x() + kInset, at);
  n_color(text_);
  if (live_->count > 0) {
    constexpr int kMost = 99;
    const std::string number = live_->count > kMost ? std::to_string(kMost) + "+" : std::to_string(live_->count);
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
    const int wide = std::max(kBadge, static_cast<int>(n_width(number.c_str())) + 2 * kGap);
    const int left = x() + w() - kInset - wide;
    N_Theme::fill_rounded(left, at, wide, kBadge, kBadge / 2.0, text_);
    n_color(color());
    n_draw(number.c_str(), left, at, wide, kBadge, NTK_ALIGN_CENTER, nullptr, 0);
    n_color(text_);
  }
  constexpr N_Align kLeft = NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP;
  // A number is beside the icon, and a text below it.
  if (live_->large) {
    n_font(NTK_HELVETICA_BOLD, kLarge);
    n_draw(live_->title.c_str(), x() + kInset + kSmallIcon + kGap, at - kGap, room - kSmallIcon - kGap, kSmallIcon + 2 * kGap, kLeft, nullptr, 0);
    at += kSmallIcon + kGap;
  } else {
    at += kSmallIcon + kGap;
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
    const int line = n_height() + 2;
    n_draw(shortened(live_->title, room).c_str(), x() + kInset, at, room, line, kLeft, nullptr, 0);
    at += line;
  }
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
  if (bottom - at < n_height()) return;
  const int lines = (bottom - at) / n_height();  // whole ones only
  n_draw(live_->text.c_str(), x() + kInset, at, room, lines * n_height(), kLeft | NTK_ALIGN_TOP | NTK_ALIGN_WRAP, nullptr, 0);
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);  // for the name
}

void AppTile::draw_picture(int sink) const {
  n_push_clip(x(), y(), w(), h());
  picture_->draw(x(), y() + sink);
  n_pop_clip();
  if (Ntk::focus() == this && N_Relief::focus_visible())
    N_Theme::line_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::rgb(RELIEF_ACCENT), 2);
}

void AppTile::draw_signs() const {
  const int side = sign_side(), small = w() > kTileUnit ? kSignIcon : kSmallSignIcon;
  const auto sign = [this, side, small](int top, N_Color colour, std::initializer_list<const char *> names) {
    N_Theme::fill_rounded(sign_x(), top, side, side, corner_of(side), colour);
    if (N_Image *icon = first_icon(names, small))
      icon->draw(sign_x() + (side - icon->w()) / 2, top + (side - icon->h()) / 2);
  };
  sign(remove_y(), N_Relief::rgb(RELIEF_PLANE), {"window-close-symbolic"});
  sign(resize_y(), N_Relief::rgb(RELIEF_PLANE), {"view-fullscreen-symbolic", "zoom-in-symbolic"});
}

int AppTile::text_height() const {
  if (line_ || w() < kTileUnit) return 0;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  return n_height() + 6;
}

}  // namespace nde
