// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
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
constexpr int kIconAt = 20, kTextAt = 56, kEdge = 24;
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
    round_window(*this, kHeight / 2, Height::Window);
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
  present(std::clamp(kTextAt + static_cast<int>(n_width(text_.c_str())) + kEdge + 1, kLeastText, kMostText), kTextSeconds);
}

void Osd::on_end(void *data) {
  auto *self = static_cast<Osd *>(data);
  if (self->waiting_.empty()) self->hide();
  else self->next();
}

void Osd::draw() {
  n_rectf(0, 0, w(), h(), N_Relief::color(RELIEF_PLANE));
  if (icon_) icon_->draw(kIconAt, (h() - icon_->h()) / 2);
  n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
  if (text_.empty()) return draw_level();
  n_color(N_Relief::color(RELIEF_TEXT));
  const int room = w() - kTextAt - kEdge;
  n_draw(shortened(text_, room).c_str(), kTextAt, 0, room, h(), NTK_ALIGN_LEFT, nullptr, 0);
}

void Osd::draw_level() const {
  constexpr int kMeterHeight = 6, kNumber = 60, kNumberEdge = 16, kFull = 100;
  const int width = w() - kTextAt - kNumber, y = (h() - kMeterHeight) / 2;
  N_Theme::fill_rounded(kTextAt, y, width, kMeterHeight, kMeterHeight / 2.0, N_Relief::color(RELIEF_LINE));
  const int part = width * std::clamp(percent_, 0, kFull) / kFull;
  if (part > 0)
    N_Theme::fill_rounded(kTextAt, y, std::max(part, kMeterHeight), kMeterHeight, kMeterHeight / 2.0,
                          N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_ACCENT));
  n_color(N_Relief::color(off_ ? RELIEF_TEXT_MUTED : RELIEF_TEXT));
  n_draw((std::to_string(percent_) + "%").c_str(), w() - kNumber, 0, kNumber - kNumberEdge, h(), NTK_ALIGN_RIGHT, nullptr, 0);
}

}  // namespace nde
