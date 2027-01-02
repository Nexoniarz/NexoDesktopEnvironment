// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "osd.hpp"

#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "look.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kLevelWidth = 300, kHeight = 52;
constexpr int kLeastText = 160, kMostText = 560;
constexpr int kSide = 64;            // beside the level: the icon at the left, the number at the right
constexpr int kEdge = 22, kGap = 12;  // around a text and its icon
constexpr int kAbove = 24;  // the taskbar
constexpr double kLevelSeconds = 1.6, kTextSeconds = 2.4;
constexpr std::size_t kMostWaiting = 4;  // a hub with everything in it isn't news for a minute

}  // namespace

Osd::Osd() : N_Shell_Window(kLevelWidth, kHeight) {
  copy_label(_("Level"));
  end();
  layer(OVERLAY);
  edges(EDGE_BOTTOM);
  gap(0, 0, 0, kAbove);
  keyboard(KEYBOARD_NEVER);
  screen(0);
}

Osd::~Osd() { Ntk::remove_timeout(on_end, this); }

void Osd::present(int width, double seconds) {
  Ntk::remove_timeout(on_end, this);
  Ntk::add_timeout(seconds, on_end, this);
  if (width != w()) {
    hide();  // it is centred when it is shown
    size(width, kHeight);
  }
  if (!shown()) {
    show();
    round_window(*this, static_cast<int>(corner_of(kHeight)), Height::Window);
  }
  redraw();
}

void Osd::show_level(N_Image *icon, int percent, bool off) {
  if (shown() && !text_.empty()) waiting_.push_front({icon_, text_});  // it has not been read yet
  text_.clear();
  icon_ = icon;
  percent_ = percent;
  off_ = off;
  copy_label(_("Level"));
  present(kLevelWidth, kLevelSeconds);
}

void Osd::show_text(N_Image *icon, const std::string &text) {
  if (waiting_.size() >= kMostWaiting) waiting_.pop_front();
  waiting_.push_back({icon, text});
  if (!shown()) next();
}

void Osd::next() {
  Text now = std::move(waiting_.front());
  waiting_.pop_front();
  icon_ = now.icon;
  text_ = std::move(now.text);
  copy_label(text_.c_str());  // for those who can't see it
  n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
  present(std::clamp(2 * kEdge + icon_room() + static_cast<int>(n_width(text_.c_str())) + 1, kLeastText, kMostText), kTextSeconds);
}

void Osd::on_end(void *data) {
  auto *self = static_cast<Osd *>(data);
  if (self->waiting_.empty()) self->hide();
  else self->next();
}

int Osd::icon_room() const { return icon_ ? icon_->w() + kGap : 0; }

void Osd::draw() {
  n_rectf(0, 0, w(), h(), N_Relief::color(RELIEF_PLANE));
  n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
  if (text_.empty()) return draw_level();
  // Both together in the middle.
  const std::string text = shortened(text_, w() - 2 * kEdge - icon_room());
  const int wide = static_cast<int>(n_width(text.c_str())) + 1, left = (w() - icon_room() - wide) / 2;
  if (icon_) icon_->draw(left, (h() - icon_->h()) / 2);
  n_color(N_Relief::color(RELIEF_TEXT));
  n_draw(text.c_str(), left + icon_room(), 0, wide, h(), NTK_ALIGN_LEFT, nullptr, 0);
}

void Osd::draw_level() const {
  constexpr int kMeterHeight = 6, kFull = 100;
  if (icon_) icon_->draw((kSide - icon_->w()) / 2, (h() - icon_->h()) / 2);
  const int width = w() - 2 * kSide, y = (h() - kMeterHeight) / 2;
  N_Theme::fill_rounded(kSide, y, width, kMeterHeight, corner_of(kMeterHeight), N_Relief::color(RELIEF_LINE));
  const int part = width * std::clamp(percent_, 0, kFull) / kFull;
  if (part > 0)
    N_Theme::fill_rounded(kSide, y, std::max(part, kMeterHeight), kMeterHeight, corner_of(kMeterHeight),
                          N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_ACCENT));
  n_color(N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_TEXT));
  n_draw((std::to_string(percent_) + "%").c_str(), w() - kSide, 0, kSide, h(), NTK_ALIGN_CENTER, nullptr, 0);
}

}  // namespace nde
