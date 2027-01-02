// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages about the taskbar and the weather in it.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <clocale>
#include <utility>

#include "flatpak.hpp"
#include "i18n.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;

// A screen with the taskbar at that edge.
void draw_screen(const std::string &edge, int x, int y, int w, int h) {
  constexpr int kBar = 8;
  n_rectf(x, y, w, h, N_Relief::color(RELIEF_LINE));
  n_color(N_Relief::color(RELIEF_ACCENT));
  if (edge == "top") n_rectf(x, y, w, kBar);
  else if (edge == "left") n_rectf(x, y, kBar, h);
  else if (edge == "right") n_rectf(x + w - kBar, y, kBar, h);
  else n_rectf(x, y + h - kBar, w, kBar);
}

// "pl" of "pl_PL.UTF-8"
std::string language() {
  const char *locale = std::setlocale(LC_MESSAGES, nullptr);
  const std::string name = locale ? locale : "";
  return name.substr(0, name.find_first_of("_.@"));
}

}  // namespace

void SettingsWindow::fill_taskbar() {
  add_title(_("Taskbar"));
  if (!has_settings()) return;
  add_heading(_("Place on the screen"));
  const std::array<std::pair<const char *, std::string>, 4> edges{
      {{"bottom", _("Bottom")}, {"top", _("Top")}, {"left", _("Left")}, {"right", _("Right")}}};
  constexpr int kCount = static_cast<int>(edges.size());
  const int width = std::min((room() - (kCount - 1) * kGap) / kCount, 140), height = width * 5 / 8;
  int x = left();
  for (const auto &[edge, name] : edges) {
    nde::add_choice(x, y_, width, height, name,
                    [this, edge = edge] { return settings_.text(nde::kTaskbarEdge) == edge; },
                    [edge = std::string(edge)](int px, int py, int pw, int ph) { draw_screen(edge, px, py, pw, ph); })
        ->on([this, edge = edge] { settings_.set(nde::kTaskbarEdge, std::string(edge)); });
    auto *label = new N_Box(x, y_ + height + 2, width, kLine);
    label->copy_label(name.c_str());
    x += width + kGap;
  }
  y_ += height + kLine + 2 * kGap;

  add_heading(_("Hiding"));
  static constexpr std::array<const char *, 3> kHiding{"never", "smart", "always"};
  auto *hiding = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: when the taskbar hides; short, as the three are side by side
  for (const char *name : {_("Always shown"), _("Smart"), _("Always hidden")}) hiding->add(name);
  hiding->value(static_cast<int>(std::ranges::find(kHiding, settings_.text(nde::kTaskbarHiding)) - kHiding.begin()));
  hiding->on([this, hiding] {
    const auto at = static_cast<std::size_t>(hiding->value());
    if (at < kHiding.size()) settings_.set(nde::kTaskbarHiding, std::string(kHiding[at]));
  });
  y_ += kKey + kGap;
  add_text(_("Smart: it hides only while a window needs its place. A hidden taskbar comes back when the pointer goes to "
             "its edge of the screen."));
  add_setting_switch(_("Small taskbar"), nde::kTaskbarSmall);
  add_setting_switch(_("Floating taskbar"), nde::kTaskbarFloats);
  add_setting_switch(_("Seconds on the clock"), nde::kTaskbarSeconds);
  add_setting_switch(_("Dots for the workspaces"), nde::kTaskbarWorkspaces);
  add_setting_switch(_("Music and films that play"), nde::kTaskbarMusic);
  add_text(_("A click shows the cover and the keys. Drawing along the title, or the wheel over it, winds."));

  add_heading(_("All programs on Start come"));
  static constexpr std::array<const char *, 3> kMotion{"below", "side", "nowhere"};
  auto *motion = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: how the list of all programs comes on the start screen
  for (const char *name : {_("From below"), _("From the side"), _("At once")}) motion->add(name);
  motion->value(static_cast<int>(std::ranges::find(kMotion, settings_.text(nde::kStartMotion)) - kMotion.begin()));
  motion->on([this, motion] {
    const auto at = static_cast<std::size_t>(motion->value());
    if (at < kMotion.size()) settings_.set(nde::kStartMotion, std::string(kMotion[at]));
  });
  y_ += kKey + kGap;
  add_setting_switch(_("Workspaces on Start"), nde::kStartWorkspaces);
  add_setting_switch(_("Live tiles: what plays, notifications, the date and the weather"), nde::kStartLive);
  add_setting_switch(_("The search on Start also finds files"), nde::kStartFiles);
  if (nde::has_flatpak()) add_setting_switch(_("The search on Start also finds programs to install (Flatpak)"), nde::kStartStore);
}

void SettingsWindow::use_place(const nde::WeatherPlace &place) {
  search_.cancel();
  searching_ = searched_ = false;
  place_typed_ = {};
  settings_.set(nde::kWeatherPlace, nde::to_text(place));
  refresh();
}

void SettingsWindow::find_place() {
  const auto first = place_typed_.text.find_first_not_of(' ');
  if (first == std::string::npos) return;
  if (const auto place = nde::place_from_coordinates(place_typed_.text)) return use_place(*place);
  searching_ = true;
  search_.start(nde::places_url(place_typed_.text.substr(first), language()), [this](std::optional<std::string> text) {
    searching_ = false;
    searched_ = true;
    found_ = text ? nde::parse_places(*text) : std::nullopt;
    refresh();
  });
  refresh();
}

void SettingsWindow::fill_weather() {
  add_title(_("Weather"));
  if (!has_settings()) return;
  const auto place = nde::place_from_text(settings_.text(nde::kWeatherPlace));
  if (place) {
    const std::string name = nde::printable(place->name), region = nde::printable(place->region);
    add_text(nde::format(_("The taskbar shows the weather in: %s"), region.empty() ? name : name + ", " + region));
    add_key(_("No weather"), left())->on([this] { settings_.set(nde::kWeatherPlace, std::string()); });
    y_ += kKey + 2 * kGap;
  } else {
    add_text(_("Choose a place, and the taskbar shows its weather. Until then nothing is asked from the internet."));
  }

  add_heading(_("City, village or hamlet, or coordinates such as 49.75, 19.97"));
  constexpr int kKeyWidth = 170;
  add_field(place_typed_, room() - kKeyWidth - kGap, [this] { find_place(); })->maximum_size(100);
  add_key(_("Search"), left() + room() - kKeyWidth)->on([this] { find_place(); });
  y_ += kKey + kGap;
  if (searching_) {
    add_text(_("Searching…"));
  } else if (searched_ && !found_) {
    add_text(_("The search didn't work. Is there a connection to the internet?"));
  } else if (searched_) {
    std::vector<nde::ListRow> rows;
    for (const nde::WeatherPlace &p : *found_)
      rows.push_back({.name = nde::printable(p.name),
                      .state = nde::printable(p.region),
                      .icon = "mark-location-symbolic",
                      .press = [this, p] { use_place(p); },
                      .password = {}});
    const int height = nde::list_height(rows);
    nde::add_list(left(), y_, room(), height, rows, _("There is no such place."), 0);
    y_ += height + kGap;
  }

  add_heading(_("Temperature"));
  auto *unit = new N_Segmented(left(), y_, std::min(room(), 240), kKey);
  for (const char *name : {"°C", "°F"}) unit->add(name);
  unit->value(settings_.on(nde::kWeatherFahrenheit) ? 1 : 0);
  unit->on([this, unit] { settings_.set(nde::kWeatherFahrenheit, unit->value() == 1); });
  y_ += kKey + kGap;
  add_text(_("Forecasts: Open-Meteo.com. Places: © OpenStreetMap contributors, through Photon. They get what you "
             "search for and the rounded coordinates of the place."));
}

}  // namespace nexo
