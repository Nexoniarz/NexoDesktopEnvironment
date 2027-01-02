// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "weather_view.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_SVG_Image.H>
#include <NTK/N_Scroll.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kWidth = 380, kEdge = 18, kInner = kWidth - 2 * kEdge;
constexpr int kHead = 48, kNow = 92, kHours = 92, kDay = 32, kFoot = 40;
constexpr int kColumns = 6, kEvery = 3;  // hours
constexpr int kMostDays = 7;

// Open-Meteo has a new forecast every hour, and asks to be asked rarely.
constexpr std::time_t kFresh = 30 * 60, kRetry = 2 * 60, kLongestRetry = 30 * 60;
constexpr std::time_t kTooOld = 3 * 60 * 60;

N_Image *weather_icon(const Forecast::Hour &hour, int size) {
  for (const char *name : weather_icons(hour.code, hour.day))
    if (N_Image *icon = find_icon(name, size)) return icon;
  return generic_weather_icon(size);
}

// The time at the place, which may be on the other side of the world.
std::string local_text(const char *format, std::int64_t time, int offset) {
  const auto there = static_cast<std::time_t>(time + offset);
  std::tm parts{};
  std::array<char, 80> text{};
  if (!gmtime_r(&there, &parts)) return {};
  // A literal in each caller, and strftime() reads no arguments but the time.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  return {text.data(), std::strftime(text.data(), text.size(), format, &parts)};
#pragma GCC diagnostic pop
}

std::string percent(int value) { return std::to_string(std::clamp(value, 0, 100)) + "%"; }

}  // namespace

N_Image *generic_weather_icon(int size) {
  constexpr const char *kCloud =
      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path fill="#8fa3b8" d="M7 19a5 5 0 0 1-.6-9.96A6 6 0 0 1 18 9.6 4.75 4.75 0 0 1 17.5 19Z"/></svg>)";
  static std::map<int, std::unique_ptr<N_SVG_Image>> kept;
  std::unique_ptr<N_SVG_Image> &icon = kept[size];
  if (!icon) {
    icon = std::make_unique<N_SVG_Image>(nullptr, kCloud);
    icon->resize(size, size);
  }
  return icon.get();
}

void WeatherSource::place(const std::string &text) {
  if (text == text_) return;
  text_ = text;
  download_.cancel();
  place_ = place_from_text(text);
  forecast_.reset();
  asked_ = 0;
  failures_ = 0;
  changed_();
  look(std::time(nullptr));
}

void WeatherSource::look(std::time_t now) {
  if (!place_) return;
  // The clock may have been set back.
  const std::time_t since = now < asked_ ? kLongestRetry : now - asked_;
  if (forecast_ && (now < got_ || now - got_ > kTooOld)) {
    forecast_.reset();
    changed_();
  }
  const std::time_t wait = failures_ == 0 ? kFresh : std::min(kRetry * failures_, kLongestRetry);
  if (asked_ != 0 && since < wait) return;
  asked_ = now;
  ++failures_;  // until it has worked
  download_.start(forecast_url(*place_), [this](const std::optional<std::string> &answer) { take(answer); });
}

void WeatherSource::take(const std::optional<std::string> &answer) {
  if (!answer) return;
  std::optional<Forecast> fresh = parse_forecast(*answer);
  if (!fresh) return;
  forecast_ = std::move(fresh);
  got_ = std::time(nullptr);
  failures_ = 0;
  changed_();
}

// The popover's round corners and its edge stay clear of what scrolls.
constexpr int kClear = 12;

class WeatherView::Sheet : public N_Widget {
 public:
  explicit Sheet(const WeatherSource &source) : N_Widget(0, 0, kWidth, 10), source_(source) {}
  bool fahrenheit = false;
  const Forecast *forecast() const { return source_.forecast(); }

 protected:
  void draw() override;

 private:
  void draw_now(const Forecast &f, int top) const;
  void draw_hours(const Forecast &f, int top) const;
  void draw_days(const Forecast &f, int top) const;
  static void text(const std::string &what, int x, int y, int w, int h, int size, Relief_Role colour,
                   N_Align align = NTK_ALIGN_LEFT, N_Font font = NTK_HELVETICA) {
    n_font(font, size);
    n_color(N_Relief::color(colour));
    n_draw(shortened(what, w).c_str(), x, y, w, h, align | NTK_ALIGN_INSIDE, nullptr, 0);
  }
  static void picture(N_Image *icon, int x, int y, int w, int h) {
    if (icon) icon->draw(x + (w - icon->w()) / 2, y + (h - icon->h()) / 2);
  }

  const WeatherSource &source_;
};

void WeatherView::Sheet::draw() {
  const auto &place = source_.place();
  const Forecast *forecast = source_.forecast();
  if (!place) return;
  int y = this->y() + kEdge - kClear;  // it may be scrolled
  text(printable(place->name), kEdge, y - 4, kInner, 26, 20, RELIEF_TEXT, NTK_ALIGN_LEFT, NTK_HELVETICA_BOLD);
  text(printable(place->region), kEdge, y + 22, kInner, 18, 12, RELIEF_TEXT_MUTED);
  if (!forecast) {
    text(_("Waiting for the forecast…"), kEdge, y + kHead, kInner, kNow, 14, RELIEF_TEXT_SECONDARY);
    return;
  }
  y += kHead;
  draw_now(*forecast, y);
  y += kNow;
  if (!forecast->hours.empty()) {
    draw_hours(*forecast, y);
    y += kHours;
  }
  draw_days(*forecast, y);
}

void WeatherView::Sheet::draw_now(const Forecast &f, int top) const {
  constexpr int kIcon = 64, kDegrees = 104, kFacts = kEdge + kIcon + kDegrees + 16;
  picture(weather_icon(f.now, kIcon), kEdge, top, kIcon, kIcon + 8);
  text(temperature_text(f.now.temperature, fahrenheit), kEdge + kIcon + 12, top, kDegrees, kIcon + 8, 44, RELIEF_TEXT);
  const int width = kWidth - kEdge - kFacts;
  text(weather_text(f.now.code), kFacts, top + 2, width, 20, 14, RELIEF_TEXT, NTK_ALIGN_LEFT, NTK_HELVETICA_BOLD);
  text(nde::format(_("Feels like %s"), temperature_text(f.feels, fahrenheit)), kFacts, top + 22, width, 18, 12, RELIEF_TEXT_SECONDARY);
  text(nde::format(_("Wind %s"), wind_text(f.wind, fahrenheit)), kFacts, top + 39, width, 18, 12, RELIEF_TEXT_SECONDARY);
  text(nde::format(_("Humidity %s"), percent(f.humidity)), kFacts, top + 56, width, 18, 12, RELIEF_TEXT_SECONDARY);
}

void WeatherView::Sheet::draw_hours(const Forecast &f, int top) const {
  constexpr int kColumn = kInner / kColumns;
  n_color(N_Relief::color(RELIEF_LINE));
  n_xyline(kEdge, top, kWidth - kEdge);
  for (int i = 0; i < kColumns; ++i) {
    const auto index = static_cast<std::size_t>(i * kEvery);
    if (index >= f.hours.size()) break;
    const Forecast::Hour &hour = f.hours[index];
    const int x = kEdge + i * kColumn;
    text(i == 0 ? std::string(_("Now")) : local_text("%H:%M", hour.time, f.utc_offset), x, top + 8, kColumn, 16, 11,
         RELIEF_TEXT_MUTED, NTK_ALIGN_CENTER);
    picture(weather_icon(hour, 24), x, top + 26, kColumn, 28);
    text(temperature_text(hour.temperature, fahrenheit), x, top + 56, kColumn, 18, 13, RELIEF_TEXT, NTK_ALIGN_CENTER);
    if (hour.rain > 0)
      text(percent(hour.rain), x, top + 72, kColumn, 14, 10, RELIEF_ACCENT, NTK_ALIGN_CENTER);
  }
}

void WeatherView::Sheet::draw_days(const Forecast &f, int top) const {
  n_color(N_Relief::color(RELIEF_LINE));
  n_xyline(kEdge, top, kWidth - kEdge);
  const auto count = std::min(f.days.size(), static_cast<std::size_t>(kMostDays));
  for (std::size_t i = 0; i < count; ++i) {
    const Forecast::Day &day = f.days[i];
    const int y = top + 6 + static_cast<int>(i) * kDay;
    // The middle of the day: its name is right even where the clocks change.
    constexpr std::int64_t kNoon = 12 * 60 * 60;
    text(i == 0 ? std::string(_("Today")) : local_text("%A", day.time + kNoon, f.utc_offset), kEdge, y, 130, kDay, 13, RELIEF_TEXT);
    picture(weather_icon({.code = day.code}, 22), kEdge + 134, y, 32, kDay);
    if (day.rain > 0)
      text(percent(day.rain), kEdge + 170, y, 48, kDay, 12, RELIEF_ACCENT);
    text(temperature_text(day.low, fahrenheit), kWidth - kEdge - 104, y, 48, kDay, 13, RELIEF_TEXT_MUTED, NTK_ALIGN_RIGHT);
    text(temperature_text(day.high, fahrenheit), kWidth - kEdge - 48, y, 48, kDay, 13, RELIEF_TEXT, NTK_ALIGN_RIGHT);
  }
}

WeatherView::WeatherView(const WeatherSource &source, std::function<void()> open_settings) : N_Popover(kWidth, 300) {
  copy_label(_("Weather"));
  scroll_ = new N_Scroll(1, kClear, kWidth - 2, 300 - kFoot - kClear);
  scroll_->color(color());
  scroll_->type(N_Scroll::VERTICAL);
  scroll_->box(NTK_NO_BOX);
  sheet_ = new Sheet(source);
  scroll_->end();
  auto *credit = new N_Box(kEdge, 0, kInner - kFoot, kFoot);
  // Their licences ask for these names, which aren't translated.
  credit->label("Open-Meteo.com · © OpenStreetMap");
  credit->labelsize(11);
  credit->labelcolor(N_Relief::color(RELIEF_TEXT_MUTED));
  credit->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  auto *key = new N_Button(kWidth - kEdge - kFoot + 8, 0, kFoot - 4, kFoot - 4);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  if (N_Image *icon = find_icon("emblem-system-symbolic", 18)) key->image(icon);
  else key->label("⚙");
  key->copy_tooltip(_("Settings"));
  if (open_settings)
    key->on([this, open_settings = std::move(open_settings)] {
      close();
      open_settings();
    });
  else key->hide();
  end();
  resizable(nullptr);
}

void WeatherView::refresh(bool fahrenheit, int most) {
  sheet_->fahrenheit = fahrenheit;
  const Forecast *f = sheet_->forecast();
  int height = kEdge - kClear + kHead + kNow;
  if (f && !f->hours.empty()) height += kHours;
  if (f) height += 12 + static_cast<int>(std::min(f->days.size(), static_cast<std::size_t>(kMostDays))) * kDay;
  constexpr int kBelow = kFoot + 4 + kClear;
  const int seen = std::clamp(height, 1, std::max(most - kBelow, 1));
  const int scrolled = std::min(scroll_->yposition(), height - seen);
  scroll_->scroll_to(0, 0);
  scroll_->resize(1, kClear, kWidth - 2, seen);
  sheet_->resize(0, kClear, kWidth, height);
  scroll_->scroll_to(0, scrolled);
  for (const int i : {1, 2}) child(i)->position(child(i)->x(), kClear + seen);
  if (h() != seen + kBelow) size(kWidth, seen + kBelow);
  redraw();
}

}  // namespace nde
