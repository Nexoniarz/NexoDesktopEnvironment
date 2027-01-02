// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bar_buttons.hpp"

#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "text.hpp"
#include "weather_view.hpp"

namespace nde {

void StartButton::draw() {
  N_Button::draw();
  constexpr int kLogo = 26;
  if (N_Image *logo = find_icon("org.nexodesktop.NDE", kLogo)) logo->draw(x() + (w() - kLogo) / 2, y() + (h() - kLogo) / 2 + (value() ? 1 : 0));
}

bool ClockButton::light(bool on) {
  if (on == light_) return false;
  light_ = on;
  redraw();
  return true;
}

// The text is in the middle, so there is as much below it.
int ClockButton::room_for_light() const { return light_ && standing_ ? 2 * (kLight + kFromEdge) : 0; }

void ClockButton::draw() {
  N_Button::draw();
  if (!light_) return;
  n_color(N_Relief::color(RELIEF_DANGER));
  n_pie(standing_ ? x() + (w() - kLight) / 2 : x() + w() - kLight - kFromEdge, y() + kFromEdge, kLight, kLight, 0, 360);
}

WorkspaceDots::WorkspaceDots(std::function<void(std::size_t)> chosen) : N_Widget(0, 0, 10, 10), chosen_(std::move(chosen)) {}

void WorkspaceDots::set(std::vector<Desk> desks) {
  if (desks == desks_) return;
  desks_ = std::move(desks);
  if (over_ && *over_ >= desks_.size()) over_.reset();
  name_it();
  redraw();
}

int WorkspaceDots::wanted_length() const { return static_cast<int>(desks_.size()) * kEach + 2 * kEnds; }

std::optional<std::size_t> WorkspaceDots::under_pointer() const {
  if (!Ntk::event_inside(this) || desks_.empty()) return std::nullopt;
  const int along = (vertical_ ? Ntk::event_y() - y() : Ntk::event_x() - x()) - kEnds;
  return static_cast<std::size_t>(std::clamp(along / kEach, 0, static_cast<int>(desks_.size()) - 1));
}

void WorkspaceDots::name_it() {
  if (!over_) return copy_tooltip(nullptr);
  const std::string &name = desks_[*over_].name;
  copy_tooltip((name.empty() ? format(_("Workspace %d"), static_cast<int>(*over_) + 1) : name).c_str());
}

int WorkspaceDots::handle(int event) {
  switch (event) {
    case NTK_ENTER:
    case NTK_MOVE:
    case NTK_LEAVE: {
      const auto now = event == NTK_LEAVE ? std::nullopt : under_pointer();
      if (now == over_) return 1;
      over_ = now;
      name_it();
      redraw();
      return 1;
    }
    case NTK_PUSH: return Ntk::event_button() == NTK_LEFT_MOUSE ? 1 : 0;  // others are for the bar's menu
    case NTK_RELEASE:
      if (const auto number = under_pointer()) chosen_(*number);
      return 1;
    case NTK_MOUSEWHEEL: {
      const auto now = std::ranges::find(desks_, true, &Desk::current);
      const int step = Ntk::event_dy() != 0 ? Ntk::event_dy() : Ntk::event_dx();
      if (now == desks_.end() || step == 0) return 1;
      const auto next = (now - desks_.begin()) + (step > 0 ? 1 : -1);
      if (next >= 0 && next < std::ssize(desks_)) chosen_(static_cast<std::size_t>(next));  // no further at the ends
      return 1;
    }
    default: return N_Widget::handle(event);
  }
}

void WorkspaceDots::draw() {
  for (std::size_t i = 0; i < desks_.size(); ++i) {
    const Desk &desk = desks_[i];
    const int middle = kEnds + static_cast<int>(i) * kEach + kEach / 2, along = desk.current ? kLong : kDot;
    const int across = vertical_ ? kDot : along, high = vertical_ ? along : kDot;
    const int left = vertical_ ? x() + (w() - across) / 2 : x() + middle - across / 2;
    const int top = vertical_ ? y() + middle - high / 2 : y() + (h() - high) / 2;
    const Relief_Role colour = desk.current ? RELIEF_ACCENT
                               : over_ == i || !desk.windows.empty() ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT_MUTED;
    N_Theme::fill_rounded(left, top, across, high, corner_of(kDot), N_Relief::color(colour));
  }
}

SignsButton::SignsButton() : N_Button(0, 0, 10, 10) {}

void SignsButton::add(N_Image *icon, std::string text) { signs_.push_back({icon, std::move(text)}); }

int SignsButton::text_width(const std::string &text) const {
  if (text.empty()) return 0;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size - (vertical_ ? 2 : 0));
  return static_cast<int>(std::ceil(n_width(text.c_str())));
}

int SignsButton::length(const Sign &sign) const {
  if (vertical_) return kIcon + (sign.text.empty() ? 0 : kLine);
  return kIcon + (sign.text.empty() ? 0 : kTextGap + text_width(sign.text));
}

int SignsButton::wanted_length() const {
  int all = kSpace;
  for (const Sign &sign : signs_) all += length(sign) + kSpace;
  return std::max(all, kIcon + 2 * kSpace);
}

void SignsButton::draw() {
  N_Button::draw();
  const int sink = value() ? 1 : 0;
  int at = (vertical_ ? y() : x()) + kSpace;
  for (const Sign &sign : signs_) {
    const int left = vertical_ ? x() + (w() - sign.icon->w()) / 2 : at;
    const int top = vertical_ ? at : y() + (h() - sign.icon->h()) / 2;
    sign.icon->draw(left, top + sink);
    if (!sign.text.empty()) {
      const int width = text_width(sign.text);  // sets the font too
      n_color(N_Relief::color(RELIEF_TEXT));
      if (vertical_)
        n_draw(sign.text.c_str(), x(), at + kIcon + sink, w(), kLine, NTK_ALIGN_CENTER, nullptr, 0);
      else
        n_draw(sign.text.c_str(), at + kIcon + kTextGap, y() + sink, width, h(), NTK_ALIGN_LEFT, nullptr, 0);
    }
    at += length(sign) + kSpace;
  }
}

StatusButton::StatusButton(std::function<Sources *()> sources) : sources_(std::move(sources)) { refresh(); }

namespace {
std::string joined(const std::vector<std::string> &users) {
  std::string out;
  for (const std::string &user : users) out += (out.empty() ? "" : ", ") + printable(user);
  return out;
}
}  // namespace

void StatusButton::refresh() {
  clear();
  std::string tip = _("Quick settings");
  if (const Sources *s = sources_()) {
    const auto add_one = [this](const std::string &name) {
      if (N_Image *icon = find_icon(name, kIcon)) SignsButton::add(icon, {});
    };
    const auto add_first = [this](const std::vector<const char *> &names, unsigned colour, std::string text) {
      for (const char *name : names)
        if (N_Image *icon = first_icon({name}, kIcon, colour)) {
          SignsButton::add(icon, std::move(text));
          return;
        }
    };
    constexpr std::size_t kMostBatteries = 2;  // all of them are in the panel
    // One of a controller that runs out in a game is worst, so those are always there.
    const auto shown = [](std::size_t i, const Battery &b) { return i < kMostBatteries || b.kind == Battery::Kind::Gamepad; };
    const std::vector<Battery> batteries = s->batteries.all();
    for (std::size_t i = 0; i < batteries.size(); ++i) {
      const Battery &b = batteries[i];
      if (shown(i, b))
        add_first(battery_icons(b), b.low ? N_Relief::color(RELIEF_DANGER) : 0, std::to_string(b.percent) + "%");
      tip += "\n" + battery_name(b) + ": " + battery_text(b);
    }
    if (const auto &users = s->camera.users(); !users.empty()) {
      add_first({"camera-web-symbolic", "camera-video-symbolic"}, N_Relief::color(RELIEF_DANGER), {});
      tip += "\n" + nde::format(_("Uses the camera: %s"), joined(users));
    }
    if (const Sound::Microphone mic = s->sound.state().microphone; !mic.users.empty()) {
      if (mic.muted) add_first({"microphone-disabled-symbolic", "microphone-sensitivity-muted-symbolic"}, 0, {});
      else add_first({"audio-input-microphone-symbolic"}, N_Relief::color(RELIEF_DANGER), {});
      tip += "\n" + nde::format(_("Uses the microphone: %s"), joined(mic.users));
    }
    if (s->bluetooth.available() && s->bluetooth.on())
      add_first({"bluetooth-active-symbolic", "bluetooth-symbolic"}, 0, {});
    if (s->network.available()) {
      add_one(network_icon(s->network));
      tip += "\n" + network_text(s->network);
    }
    if (const Sound::State sound = s->sound.state(); sound.available) {
      add_one(sound_icon(sound));
      tip += "\n" + (sound.muted ? std::string(_("Sound (muted)"))
                                 : nde::format(_("Sound: %d%%"), sound.percent));
    }
  }
  if (empty())
    if (N_Image *icon = find_icon("emblem-system-symbolic", kIcon)) SignsButton::add(icon, {});
  copy_tooltip(tip.c_str());
}

int StatusButton::handle(int event) {
  if (event == NTK_MOUSEWHEEL)
    if (Sources *s = sources_()) {
      constexpr int kStep = 5;
      s->sound.set_percent(s->sound.state().percent - Ntk::event_dy() * kStep);
      return 1;
    }
  return N_Button::handle(event);
}

bool WeatherButton::refresh(const WeatherSource &source, bool fahrenheit) {
  clear();
  const Forecast *forecast = source.forecast();
  if (!forecast) return false;
  N_Image *icon = nullptr;
  for (const char *name : weather_icons(forecast->now.code, forecast->now.day))
    if (!icon) icon = find_icon(name, kIcon);
  const std::string degrees = temperature_text(forecast->now.temperature, fahrenheit);
  if (!icon) icon = generic_weather_icon(kIcon);
  add(icon, degrees);
  copy_tooltip((source.place()->name + "\n" + weather_text(forecast->now.code) + ", " + degrees).c_str());
  return true;
}

TaskButton::TaskButton(std::string id) : N_Button(0, 0, 10, 10), key(std::move(id)) {
  visible_focus(0);
  N_Relief::style(this, RELIEF_STYLE_QUIET);
}

void TaskButton::set(const App *app, std::vector<Task> tasks, xcb_window_t active, Tasks &source,
                     int icon_size, Side edge) {
  edge_ = edge;
  windows = std::move(tasks);
  app_id = app ? app->id : std::string();
  title = app ? app->name : windows.empty() ? key : windows.front().title;
  copy_tooltip(windows.empty() ? title.c_str() : nullptr);  // the previews tell more
  is_active = std::ranges::find(windows, active, &Task::window) != windows.end();
  attention = !is_active && std::ranges::any_of(windows, &Task::attention);
  // What runs is a key that stands up; the one in use is pressed.
  N_Relief::style(this, windows.empty() ? RELIEF_STYLE_QUIET : RELIEF_STYLE_KEY);
  value(is_active);
  if (!image() || icon_size != size_) {
    size_ = icon_size;
    image(nullptr);
    load_icon(app, source);
  }
  redraw();
}

int TaskButton::handle(int event) {
  constexpr int kDragStart = 8;  // pixels until a press is a drag
  switch (event) {
    case NTK_ENTER:
    case NTK_LEAVE: hovered(event == NTK_ENTER); break;
    case NTK_PUSH:
      pushed_x_ = Ntk::event_x();
      pushed_y_ = Ntk::event_y();
      is_dragged_ = false;
      break;
    case NTK_DRAG:
      if (!pinned || !Ntk::event_button1()) break;
      if (!is_dragged_ && std::abs(Ntk::event_x() - pushed_x_) < kDragStart &&
          std::abs(Ntk::event_y() - pushed_y_) < kDragStart)
        break;
      is_dragged_ = true;
      dragged();
      return 1;
    case NTK_RELEASE:
      if (!is_dragged_) break;
      is_dragged_ = false;
      value(is_active);  // it was moved, not pressed
      dropped();
      return 1;
    default: break;
  }
  return N_Button::handle(event);
}

void TaskButton::draw() {
  N_Button::draw();
  if (windows.empty()) return;
  // The lights: a long one for the program in use, else one for each window. They
  // are at the edge of the screen when the bar stands, else below the picture.
  constexpr int kLight = 4, kLong = 16, kGap = 3, kMaxLights = 3, kFromEdge = 4;
  const bool standing = edge_ == Side::Left || edge_ == Side::Right;
  n_color(N_Relief::color(attention ? RELIEF_WARNING : is_active ? RELIEF_ACCENT : RELIEF_TEXT_MUTED));
  const int count = is_active ? 1 : std::min(static_cast<int>(windows.size()), kMaxLights);
  const int each = is_active ? kLong : kLight, all = count * each + (count - 1) * kGap;
  const int across = edge_ == Side::Left ? x() + kFromEdge
                     : standing          ? x() + w() - kFromEdge - kLight
                                         : y() + h() - kFromEdge - kLight;
  int along = standing ? y() + (h() - all) / 2 : x() + (w() - all) / 2;
  for (int i = 0; i < count; ++i, along += each + kGap) {
    const int left = standing ? across : along, top = standing ? along : across;
    const int width = standing ? kLight : each, height = standing ? each : kLight;
    if (each == kLight) n_pie(left, top, kLight, kLight, 0, 360);
    else n_rounded_rectf(left, top, width, height, kLight / 2);
  }
}

void TaskButton::load_icon(const App *app, Tasks &source) {
  if (app) image(find_icon(app->icon, size_));
  if (!image() && !windows.empty()) {
    const IconPixels icon = source.icon(windows.front().window, size_);
    if (!icon.pixels.empty()) {
      const N_RGB_Image borrowed(icon.pixels.data(), icon.width, icon.height, 4);
      picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
      picture_->scale(size_, size_, 1, 1);
      image(picture_.get());
    }
  }
  if (!image()) image(generic_icon(size_));
  if (!image()) copy_label(title.substr(0, 1).c_str());
}

}  // namespace nde
