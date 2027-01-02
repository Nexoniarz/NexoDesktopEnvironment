// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The weather at a place, and finding that place. Forecasts come from
// Open-Meteo (CC BY 4.0), places from OpenStreetMap (ODbL) through Photon, which
// knows villages and hamlets too. Nothing is asked before the user has chosen a
// place; then only its rounded coordinates are sent. No toolkit in here.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct WeatherPlace {
  double latitude = 0, longitude = 0;
  std::string name;    // "Pcim"
  std::string region;  // "powiat myślenicki, województwo małopolskie"
  bool operator==(const WeatherPlace &) const = default;
};

// In the settings a place is one text; an empty or wrong one is no place.
std::string to_text(const WeatherPlace &place);
std::optional<WeatherPlace> place_from_text(std::string_view text);

// "50.06, 19.94" typed instead of a name.
std::optional<WeatherPlace> place_from_coordinates(std::string_view typed);

std::string places_url(const std::string &name, std::string_view language);
// What the search has found, the best first; nothing if that is no answer.
std::optional<std::vector<WeatherPlace>> parse_places(const std::string &json);

struct Forecast {
  struct Hour {
    std::int64_t time = 0;
    double temperature = 0;  // degrees Celsius
    int code = 0;            // as the WMO numbers weather
    bool day = true;
    int rain = 0;            // how likely, percent
  };
  struct Day {
    std::int64_t time = 0;
    int code = 0;
    double low = 0, high = 0;
    int rain = 0;
  };
  Hour now;
  double feels = 0, wind = 0;  // km/h
  int humidity = 0;
  int utc_offset = 0;          // seconds, there
  std::vector<Hour> hours;
  std::vector<Day> days;
};

std::string forecast_url(const WeatherPlace &place);
std::optional<Forecast> parse_forecast(const std::string &json);

std::string weather_text(int code);
// Names in icon themes, the best first.
std::vector<const char *> weather_icons(int code, bool day);

std::string temperature_text(double celsius, bool fahrenheit);  // "-3°"
std::string wind_text(double kmh, bool miles);

}  // namespace nde
