// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The weather on the taskbar: a forecast that stays fresh, and the window that
// shows it.
#pragma once

#include <NTK/N_Popover.H>

#include <ctime>
#include <functional>
#include <optional>
#include <string>

#include "download.hpp"
#include "weather.hpp"

class N_Image;
class N_Scroll;

namespace nde {

// A cloud of our own, for icon themes that know no weather.
N_Image *generic_weather_icon(int size);

class WeatherSource {
 public:
  explicit WeatherSource(std::function<void()> changed) : changed_(std::move(changed)) {}

  // As it is in the settings; an empty one stops everything.
  void place(const std::string &text);
  // From time to time: gets a new forecast when the last one is old.
  void look(std::time_t now);

  const std::optional<WeatherPlace> &place() const { return place_; }
  const Forecast *forecast() const { return forecast_ ? &*forecast_ : nullptr; }

 private:
  void take(const std::optional<std::string> &answer);

  std::function<void()> changed_;
  std::string text_;
  std::optional<WeatherPlace> place_;
  std::optional<Forecast> forecast_;
  std::time_t asked_ = 0, got_ = 0;
  int failures_ = 0;
  Download download_;
};

class WeatherView : public N_Popover {
 public:
  WeatherView(const WeatherSource &source, std::function<void()> open_settings);

  // No higher than `most`: the forecast scrolls then.
  void refresh(bool fahrenheit, int most);

 private:
  class Sheet;
  N_Scroll *scroll_ = nullptr;
  Sheet *sheet_ = nullptr;
};

}  // namespace nde
