// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages that only the overlay has: what is wanted in the middle of a game,
// what plays, and the way out of the session.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Slider.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "pad_words.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12, kLine = 22;
constexpr double kSecond = 1;

std::string in_percent(int value) { return std::to_string(value) + "%"; }

}  // namespace

void SettingsWindow::fill_quick() {
  add_title(_("Quick settings"));
  if (const nde::Sound::State sound = sound_.state(); sound.available) {
    add_slider(_("Sound"), {0, 100, 2}, sound.percent, in_percent, [this](int percent) { sound_.set_percent(percent); });
    add_switch(_("Muted"), sound.muted, [this](bool on) { sound_.set_muted(on); });
    if (sound.microphone.available)
      add_switch(_("Microphone"), !sound.microphone.muted, [this](bool on) { sound_.set_microphone_muted(!on); });
  }
  brightness_.refresh();
  if (brightness_.available())
    add_slider(_("Brightness"), {1, 100, 2}, brightness_.percent(), in_percent, [this](int percent) { brightness_.set_percent(percent); });
  if (network_.available() && network_.has_wifi())
    add_switch(_("Wi-Fi"), network_.wifi_on(), [this](bool on) { network_.set_wifi(on); });
  if (bluetooth_.available()) add_switch(_("Bluetooth"), bluetooth_.on(), [this](bool on) { bluetooth_.set_on(on); });
  if (settings_.available()) {
    add_setting_switch(_("Night light"), nde::kNightLight);
    add_setting_switch(_("Do not disturb"), nde::kDoNotDisturb);
  }
  N_Button *mouse = add_key(_("Mouse on or off"), left());
  mouse->on([] { nde::tell_pads(nde::PadWord::Mouse); });
  add_key(_("On-screen keyboard"), left() + mouse->w() + kGap)->on([] { nde::tell_pads(nde::PadWord::Keyboard); });
  y_ += kKey + kGap;
}

void SettingsWindow::fill_music() {
  add_title(_("Music"));
  const nde::Player *player = players_ ? players_->current() : nullptr;
  if (!player) return add_text(_("Nothing plays."));
  auto *title = new N_Box(left(), y_, room(), kLine + kGap);
  title->copy_label(nde::printable(player->title.empty() ? player->name : player->title).c_str());
  title->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
  title->labelfont(NTK_HELVETICA_BOLD);
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  y_ += kLine + kGap;
  std::string by = nde::printable(player->artist);
  if (!player->album.empty()) by += (by.empty() ? "" : " – ") + nde::printable(player->album);
  add_text(by.empty() ? nde::printable(player->name) : by);

  constexpr int kTime = 130, kHeight = 28, kStep = 5;  // seconds
  const auto seconds = [](std::chrono::microseconds time) { return static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(time).count()); };
  if (player->length.count() > 0) {
    played_ = new N_Slider(left(), y_, room() - kTime, kHeight);
    played_->type(NTK_HOR_FILL_SLIDER);
    played_->bounds(0, seconds(player->length));
    played_->step(kStep);
    played_->value(seconds(player->position()));
    played_->copy_tooltip(_("Where it is"));
    // Once it is let go: many players stop for a moment each time.
    played_->when(NTK_WHEN_RELEASE);
    played_->on([this] { players_->seek(std::chrono::seconds(static_cast<long>(played_->value()))); });
    if (!player->seekable()) played_->deactivate();
    played_text_ = new N_Box(left() + room() - kTime, y_, kTime, kHeight);
    played_text_->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
    y_ += kHeight + kGap;
    show_played();
    Ntk::add_timeout(kSecond, on_played, this);
  }
  auto key = [this, x = left()](const char *name, std::initializer_list<const char *> icons, const char *method, bool can) mutable {
    N_Button *button = add_key(name, x);
    constexpr int kIcon = 18;
    button->image(nde::first_icon(icons, kIcon));
    button->align(NTK_ALIGN_IMAGE_NEXT_TO_TEXT);
    button->on([this, method] { players_->tell(method); });
    if (!can) button->deactivate();
    x += button->w() + kGap;
  };
  key(_("The one before"), {"media-skip-backward-symbolic"}, "Previous", player->can_previous);
  if (player->playing) key(_("Pause"), {"media-playback-pause-symbolic"}, "PlayPause", player->can_play);
  else key(_("Play"), {"media-playback-start-symbolic"}, "PlayPause", player->can_play);
  key(_("The next one"), {"media-skip-forward-symbolic"}, "Next", player->can_next);
  y_ += kKey + kGap;
}

void SettingsWindow::show_played() {
  const nde::Player *player = players_->current();
  if (!played_ || !player) return;
  const auto at = player->position();
  if (Ntk::pushed() != played_) played_->value(static_cast<double>(std::chrono::duration_cast<std::chrono::seconds>(at).count()));
  played_text_->copy_label((nde::play_time(at) + " / " + nde::play_time(player->length)).c_str());
  redraw();
}

void SettingsWindow::on_played(void *data) {
  auto *self = static_cast<SettingsWindow *>(data);
  if (!self->played_) return;
  self->show_played();
  Ntk::repeat_timeout(kSecond, on_played, data);
}

// The question is on the page, so that a controller can answer it.
void SettingsWindow::fill_session() {
  add_title(_("Leave"));
  const std::vector<nde::Power::Action> actions = power_.all();
  if (leaving_ >= 0 && static_cast<std::size_t>(leaving_) < actions.size()) {
    const nde::Power::Action &asked = actions[static_cast<std::size_t>(leaving_)];
    add_text(asked.question);
    const auto back = [this] {
      leaving_ = -1;
      from_first_ = true;
      refresh();
    };
    N_Button *no = add_key(_("Cancel"), left());
    no->on(back);
    N_Button *yes = add_key(asked.yes, left() + no->w() + kGap);
    N_Relief::style(yes, RELIEF_STYLE_DANGER);
    yes->on([back, press = asked.press] {
      back();
      press();
    });
    y_ += kKey + kGap;
    return;
  }
  if (actions.empty()) add_text(_("Nothing of that can be done here."));
  for (std::size_t i = 0; i < actions.size(); ++i) {
    const nde::Power::Action &action = actions[i];
    N_Button *button = add_key(action.name, left());
    button->size(room(), kKey);
    constexpr int kIcon = 20;
    button->image(nde::first_icon(action.icons, kIcon));
    button->align(NTK_ALIGN_IMAGE_NEXT_TO_TEXT);
    button->on([this, i, press = action.press, asks = !action.question.empty()] {
      if (!asks) return press();
      leaving_ = static_cast<int>(i);
      from_first_ = true;
      refresh();
    });
    y_ += kKey + kGap;
  }
}

}  // namespace nexo
