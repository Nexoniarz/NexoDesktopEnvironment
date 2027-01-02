// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "music_view.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string_view>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kIcon = 18, kSpace = 8, kTextGap = 6, kLongestTitle = 150;
constexpr int kLine = 3, kLineEdge = 8;  // how far the piece is
constexpr double kSecond = 1;
constexpr std::chrono::seconds kStep{5};  // of the wheel

constexpr int kWidth = 360, kEdge = 16, kGap = 8, kInner = kWidth - 2 * kEdge;
constexpr int kCover = 96, kKey = 40, kTrack = 24, kTime = 56, kTextLine = 22;
constexpr int kTrackEdge = 10, kLetterEdge = 3;  // from a slider, and a text, to what is seen of it
constexpr int kHeight = 2 * kEdge + kCover + kGap + kTrack + kTextLine / 2 + kKey;

N_Image *icon_of(const Player &player, int size) {
  N_Image *icon = player.entry.empty() ? nullptr : find_icon(player.entry, size);
  if (!icon) {
    // Many have an icon with the name they have on the bus: org.mpris.MediaPlayer2.vlc.instance7
    constexpr std::size_t kBefore = std::string_view("org.mpris.MediaPlayer2.").size();
    const std::string rest = player.bus.substr(std::min(kBefore, player.bus.size()));
    icon = find_icon(rest.substr(0, rest.find('.')), size);
  }
  return icon ? icon : first_icon({"audio-x-generic-symbolic", "folder-music-symbolic", "audio-volume-high-symbolic"}, size);
}

// The names of covers often don't say what they are.
std::string picture_type(const std::filesystem::path &file) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(file, error)) return {};
  std::array<char, 4> start{};
  std::ifstream in(file, std::ios::binary);
  in.read(start.data(), start.size());
  const std::string_view bytes(start.data(), static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  if (bytes == "\x89PNG") return "image/png";
  return bytes.starts_with("\xFF\xD8") ? "image/jpeg" : "";
}

double part_of(const Player &player) {
  if (player.length.count() <= 0) return 0;
  return static_cast<double>(player.position().count()) / static_cast<double>(player.length.count());
}

std::chrono::microseconds at_part(const Player &player, double part) {
  return std::chrono::microseconds(std::llround(part * static_cast<double>(player.length.count())));
}

}  // namespace

MusicButton::MusicButton(std::function<Players *()> players) : N_Button(0, 0, 10, 10), players_(std::move(players)) {}

MusicButton::~MusicButton() { Ntk::remove_timeout(on_second, this); }

const Player *MusicButton::player() const {
  const Players *players = players_();
  const Player *player = players ? players->current() : nullptr;
  return player && !player->stopped ? player : nullptr;
}

bool MusicButton::refresh() {
  Ntk::remove_timeout(on_second, this);
  const Player *now = player();
  if (!now) {
    winding_.reset();
    return false;
  }
  title_ = now->title.empty() ? now->name : now->title;
  std::string tip = title_;
  if (!now->artist.empty()) tip += "\n" + now->artist;
  copy_tooltip(tip.c_str());
  copy_label("");
  if (now->playing && now->length.count() > 0) Ntk::add_timeout(kSecond, on_second, this);
  return true;
}

void MusicButton::on_second(void *self) {
  auto *button = static_cast<MusicButton *>(self);
  const Player *now = button->player();
  if (!now || !now->playing || !button->visible()) return;
  button->window()->damage(NTK_DAMAGE_ALL, button->x(), button->y(), button->w(), button->h());  // the bar is behind it
  Ntk::repeat_timeout(kSecond, on_second, self);
}

int MusicButton::wanted_length() const {
  if (vertical_ || title_.empty()) return kIcon + 2 * kSpace;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  const int text = std::min(static_cast<int>(std::ceil(n_width(title_.c_str()))), kLongestTitle);
  constexpr int kShortest = 60;  // room to wind in
  return kIcon + kTextGap + std::max(text, kShortest) + 2 * kSpace;
}

double MusicButton::part() const {
  const int from = (vertical_ ? y() : x()) + kLineEdge, length = (vertical_ ? h() : w()) - 2 * kLineEdge;
  const int at = vertical_ ? Ntk::event_y() : Ntk::event_x();
  return length > 0 ? std::clamp(static_cast<double>(at - from) / length, 0.0, 1.0) : 0;
}

int MusicButton::handle(int event) {
  constexpr int kDragStart = 6;  // pixels until a press winds
  const Player *now = player();
  const bool winds = now && now->seekable();
  switch (event) {
    case NTK_MOUSEWHEEL:
      if (!winds) return 1;
      players_()->seek(now->position() - Ntk::event_dy() * kStep);
      window()->redraw();
      return 1;
    case NTK_PUSH:
      pushed_at_ = vertical_ ? Ntk::event_y() : Ntk::event_x();
      winding_.reset();
      break;
    case NTK_DRAG:
      if (!winds || !Ntk::event_button1()) break;
      if (!winding_ && std::abs((vertical_ ? Ntk::event_y() : Ntk::event_x()) - pushed_at_) < kDragStart) break;
      winding_ = part();
      value(0);
      window()->redraw();
      return 1;
    case NTK_RELEASE:
      if (!winding_) break;
      if (winds) players_()->seek(at_part(*now, *winding_));
      winding_.reset();
      value(0);
      window()->redraw();
      return 1;
    default: break;
  }
  return N_Button::handle(event);
}

void MusicButton::draw() {
  N_Button::draw();
  const Player *now = player();
  if (!now) return;
  const int sink = value() ? 1 : 0;
  if (N_Image *icon = icon_of(*now, kIcon))
    icon->draw(vertical_ ? x() + (w() - icon->w()) / 2 : x() + kSpace, y() + (h() - icon->h()) / 2 + sink);
  if (!vertical_) {
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(now->playing ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    const int left = kSpace + kIcon + kTextGap, room = w() - left - kSpace;
    const std::string text = winding_ ? play_time(at_part(*now, *winding_)) + " / " + play_time(now->length) : title_;
    n_draw(shortened(text, room).c_str(), x() + left, y() + sink, room, h(), NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  }
  if (now->length.count() <= 0) return;
  const int thick = winding_ ? 2 * kLine : kLine, room = (vertical_ ? h() : w()) - 2 * kLineEdge;
  const int done = static_cast<int>(std::lround(std::clamp(winding_.value_or(part_of(*now)), 0.0, 1.0) * room));
  const auto line = [&](int length, Relief_Role role) {
    if (length < thick) return;
    if (vertical_) N_Theme::fill_rounded(x() + w() - thick - 1, y() + kLineEdge, thick, length, thick / 2.0, N_Relief::color(role));
    else N_Theme::fill_rounded(x() + kLineEdge, y() + h() - thick - 2, length, thick, thick / 2.0, N_Relief::color(role));
  };
  line(room, RELIEF_LINE);
  line(done, now->playing || winding_ ? RELIEF_ACCENT : RELIEF_TEXT_MUTED);
}

// The picture of the album, or that of the program. A click opens the program.
class MusicView::Cover : public N_Button {
 public:
  Cover(int x, int y, MusicView &view) : N_Button(x, y, kCover, kCover), view_(view) {
    visible_focus(0);
    on([this] {
      view_.players_.raise();
      view_.close();
    });
  }

 protected:
  void draw() override {
    const Player *player = view_.players_.current();
    if (!player) return;
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::color(RELIEF_WELL));
    N_Image *picture = nullptr;
    constexpr std::uint64_t kBiggest = 20U * 1024 * 1024;
    std::error_code error;
    if (const std::string type = player->cover.empty() ? "" : picture_type(player->cover); !type.empty()) {
      const auto size = std::filesystem::file_size(player->cover, error);
      const auto time = std::filesystem::last_write_time(player->cover, error).time_since_epoch().count();
      if (!error) picture = view_.covers_.of({.path = player->cover, .type = type, .size = size, .time = static_cast<std::int64_t>(time)}, kBiggest);
    }
    constexpr int kProgram = 48;
    if (!picture) picture = icon_of(*player, kProgram);
    if (picture) picture->draw(x() + (w() - picture->w()) / 2, y() + (h() - picture->h()) / 2);
  }

 private:
  MusicView &view_;
};

MusicView::MusicView(Players &players) : N_Popover(kWidth, kHeight), players_(players), covers_([this] { redraw(); }) {
  copy_label(_("What plays"));
  covers_.room(kCover, kCover);
  cover_ = new Cover(kEdge, kEdge, *this);
  constexpr int kLeft = kEdge + kCover + 2 * kGap, kRoom = kWidth - kEdge - kLeft;
  const auto text = [](int x, int y, int w, int h, Relief_Role role, N_Align align) {
    auto *box = new N_Box(x, y, w, h);
    box->align(align | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    box->labelcolor(N_Relief::color(role));
    return box;
  };
  title_ = text(kLeft, kEdge + kGap, kRoom, kTextLine + 4, RELIEF_TEXT, NTK_ALIGN_LEFT);
  title_->labelfont(NTK_HELVETICA_BOLD);
  title_->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
  artist_ = text(kLeft, kEdge + kGap + kTextLine + 8, kRoom, kTextLine, RELIEF_TEXT_SECONDARY, NTK_ALIGN_LEFT);
  album_ = text(kLeft, kEdge + kGap + 2 * kTextLine + 8, kRoom, kTextLine, RELIEF_TEXT_MUTED, NTK_ALIGN_LEFT);
  int y = kEdge + kCover + kGap;
  line_ = new N_Slider(kEdge - kTrackEdge, y, kInner + 2 * kTrackEdge, kTrack);
  line_->type(NTK_HOR_FILL_SLIDER);
  line_->bounds(0, 1);
  line_->copy_tooltip(_("Where it is"));
  // Only where it is let go: many players stop for a moment each time.
  line_->when(NTK_WHEN_CHANGED | NTK_WHEN_RELEASE);
  line_->on([this] {
    const Player *player = players_.current();
    if (!player) return;
    const auto to = at_part(*player, line_->value());
    if (Ntk::pushed() == line_) at_->copy_label(play_time(to).c_str());
    else players_.seek(to);
    redraw();
  });
  y += kTrack;
  at_ = text(kEdge - kLetterEdge, y, kTime, kTextLine, RELIEF_TEXT_MUTED, NTK_ALIGN_LEFT);
  length_ = text(kWidth - kEdge - kTime + kLetterEdge, y, kTime, kTextLine, RELIEF_TEXT_MUTED, NTK_ALIGN_RIGHT);
  const auto key = [this, y](int place, const char *tip, std::initializer_list<const char *> icons, const char *method) {
    constexpr int kKeys = 3, kAll = kKeys * kKey + (kKeys - 1) * kGap;
    auto *button = new N_Button((kWidth - kAll) / 2 + place * (kKey + kGap), y + kTextLine / 2, kKey, kKey);
    N_Relief::style(button, place == 1 ? RELIEF_STYLE_KEY : RELIEF_STYLE_QUIET);
    button->image(first_icon(icons, kIcon));
    button->copy_tooltip(tip);
    button->on([this, method] { players_.tell(method); });
    return button;
  };
  previous_ = key(0, _("The one before"), {"media-skip-backward-symbolic"}, "Previous");
  play_ = key(1, _("Play or pause"), {"media-playback-start-symbolic"}, "PlayPause");
  next_ = key(2, _("The next one"), {"media-skip-forward-symbolic"}, "Next");
  end();
  resizable(nullptr);
}

MusicView::~MusicView() { Ntk::remove_timeout(on_second, this); }

void MusicView::hide() {
  Ntk::remove_timeout(on_second, this);
  N_Popover::hide();
}

void MusicView::show_time() {
  const Player *player = players_.current();
  if (!player || Ntk::pushed() == line_) return;
  const bool known = player->length.count() > 0;
  line_->value(part_of(*player));
  at_->copy_label(play_time(player->position()).c_str());
  length_->copy_label(known ? play_time(player->length).c_str() : "");
  if (player->seekable()) line_->activate();
  else line_->deactivate();
}

void MusicView::on_second(void *self) {
  auto *view = static_cast<MusicView *>(self);
  const Player *player = view->players_.current();
  if (!view->shown() || !player || !player->playing) return;
  view->show_time();
  view->redraw();
  Ntk::repeat_timeout(kSecond, on_second, self);
}

void MusicView::refresh() {
  Ntk::remove_timeout(on_second, this);
  const Player *player = players_.current();
  if (!player) return;
  const auto show = [](N_Box *box, const std::string &text) {
    n_font(box->labelfont(), box->labelsize());
    box->copy_label(shortened(text, box->w()).c_str());
    box->copy_tooltip(text.c_str());
  };
  show(title_, player->title.empty() ? player->name : player->title);
  show(artist_, player->artist);
  show(album_, player->album.empty() && !player->title.empty() ? player->name : player->album);
  play_->image(first_icon({player->playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic"}, kIcon));
  const auto enable = [](N_Button *button, bool on) {
    if (on) button->activate();
    else button->deactivate();
  };
  enable(previous_, player->can_previous);
  enable(play_, player->can_play);
  enable(next_, player->can_next);
  show_time();
  redraw();
  if (player->playing) Ntk::add_timeout(kSecond, on_second, this);
}

}  // namespace nde
