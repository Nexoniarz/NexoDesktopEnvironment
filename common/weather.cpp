// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "weather.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <nlohmann/json.hpp>

#include "i18n.hpp"

namespace nde {

namespace {

using nlohmann::json;

constexpr double kMostLatitude = 90, kMostLongitude = 180;
constexpr std::size_t kLongestName = 100;

bool is_on_earth(double latitude, double longitude) {
  return std::abs(latitude) <= kMostLatitude && std::abs(longitude) <= kMostLongitude;  // no NaN either
}

// With a point in every language. Two digits are about a kilometre: enough for
// the weather, and nobody has to know more.
std::string coordinate(double value) {
  constexpr int kDigits = 2;
  std::array<char, 32> text{};
  const auto [end, error] =
      std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed, kDigits);
  return error == std::errc() ? std::string(text.data(), end) : std::string("0");
}

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t";
  const auto first = text.find_first_not_of(kSpace);
  if (first == std::string_view::npos) return {};
  return text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}

std::optional<double> number(std::string_view text) {
  text = trimmed(text);
  double value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) return {};
  return value;
}

std::string escaped(std::string_view text) {
  constexpr std::string_view kHex = "0123456789ABCDEF";
  constexpr std::string_view kPlain = "-_.~";
  std::string out;
  for (const char ch : text) {
    const auto byte = static_cast<unsigned char>(ch);
    const bool letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9');
    if (letter || kPlain.find(ch) != std::string_view::npos) {
      out += ch;
    } else {
      out += '%';
      out += kHex[byte >> 4U];
      out += kHex[byte & 0xFU];
    }
  }
  return out;
}

// Names go into one line of a file, and onto the bus.
std::string clean(std::string text) {
  std::erase_if(text, [](char ch) { return static_cast<unsigned char>(ch) < 0x20 || ch == 0x7F || ch == ';'; });
  if (text.size() > kLongestName) {
    std::size_t end = kLongestName;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80) --end;  // not within a letter
    text.resize(end);
  }
  return text;
}

std::string text_of(const json &object, const char *key) {
  const auto it = object.find(key);
  return it != object.end() && it->is_string() ? clean(it->get<std::string>()) : std::string();
}

std::optional<double> number_of(const json &object, const char *key) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_number()) return {};
  const auto value = it->get<double>();
  if (!std::isfinite(value) || std::abs(value) > 1e12) return {};  // so that it fits every type
  return value;
}

// The list of this name, when it has `count` numbers. Missing ones are 0.
std::vector<double> numbers_of(const json &object, const char *key, std::size_t count) {
  std::vector<double> out(count, 0);
  const auto it = object.find(key);
  if (it == object.end() || !it->is_array()) return out;
  for (std::size_t i = 0; i < std::min(count, it->size()); ++i)
    if (const json &v = (*it)[i]; v.is_number())
      if (const auto value = v.get<double>(); std::isfinite(value) && std::abs(value) < 1e12) out[i] = value;
  return out;
}

int whole(double value) { return static_cast<int>(std::lround(std::clamp(value, -1e6, 1e6))); }

std::size_t times_in(const json &object) {
  constexpr std::size_t kMost = 200;
  const auto it = object.find("time");
  return it != object.end() && it->is_array() ? std::min(it->size(), kMost) : 0;
}

}  // namespace

std::string to_text(const WeatherPlace &place) {
  return coordinate(place.latitude) + ";" + coordinate(place.longitude) + ";" + clean(place.name) + ";" +
         clean(place.region);
}

std::optional<WeatherPlace> place_from_text(std::string_view text) {
  std::array<std::string_view, 4> part{};
  for (std::string_view &p : part) {
    const auto end = text.find(';');
    p = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
  }
  const auto latitude = number(part[0]), longitude = number(part[1]);
  if (!latitude || !longitude || !is_on_earth(*latitude, *longitude) || part[2].empty()) return {};
  return WeatherPlace{*latitude, *longitude, std::string(part[2]), std::string(part[3])};
}

std::optional<WeatherPlace> place_from_coordinates(std::string_view typed) {
  const auto comma = typed.find_first_of(",;");
  if (comma == std::string_view::npos) return {};
  const auto latitude = number(typed.substr(0, comma)), longitude = number(typed.substr(comma + 1));
  if (!latitude || !longitude || !is_on_earth(*latitude, *longitude)) return {};
  return WeatherPlace{*latitude, *longitude, coordinate(*latitude) + ", " + coordinate(*longitude), {}};
}

std::string places_url(const std::string &name, std::string_view language) {
  // Another server for the tests.
  const char *server = std::getenv("NDE_PLACES_SERVER");
  std::string url = std::string(server ? server : "https://photon.komoot.io") + "/api/?limit=12&q=" + escaped(name);
  for (const char *layer : {"city", "locality", "district"}) url.append("&layer=").append(layer);
  // The others get the names that people there use.
  for (const std::string_view known : {"en", "de", "fr"})
    if (language == known) url.append("&lang=").append(known);
  return url;
}

std::optional<std::vector<WeatherPlace>> parse_places(const std::string &text) {
  const json root = json::parse(text, nullptr, false);
  if (!root.is_object()) return {};
  const auto found = root.find("features");
  if (found == root.end() || !found->is_array()) return {};
  std::vector<WeatherPlace> out;
  for (const json &feature : *found) {
    if (!feature.is_object()) continue;
    const auto geometry = feature.find("geometry"), properties = feature.find("properties");
    if (geometry == feature.end() || !geometry->is_object() || properties == feature.end() ||
        !properties->is_object())
      continue;
    const std::vector<double> at = numbers_of(*geometry, "coordinates", 2);
    WeatherPlace place{at[1], at[0], text_of(*properties, "name"), {}};
    // What it is part of, the nearest first.
    for (const char *key : {"city", "county", "state", "country"}) {
      const std::string part = text_of(*properties, key);
      if (part.empty() || part == place.name || place.region.find(part) != std::string::npos) continue;
      place.region += (place.region.empty() ? "" : ", ") + part;
    }
    place.region = clean(place.region);
    if (place.name.empty() || !is_on_earth(place.latitude, place.longitude)) continue;
    // A village and its administration are two there.
    const auto same = [&place](const WeatherPlace &p) { return p.name == place.name && p.region == place.region; };
    if (std::ranges::none_of(out, same)) out.push_back(std::move(place));
  }
  return out;
}

std::string forecast_url(const WeatherPlace &place) {
  const char *server = std::getenv("NDE_WEATHER_SERVER");
  return std::string(server ? server : "https://api.open-meteo.com") + "/v1/forecast?latitude=" +
         coordinate(place.latitude) + "&longitude=" + coordinate(place.longitude) +
         "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m"
         "&hourly=temperature_2m,weather_code,precipitation_probability,is_day&forecast_hours=24"
         "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
         "&forecast_days=7&timezone=auto&timeformat=unixtime";
}

std::optional<Forecast> parse_forecast(const std::string &text) {
  const json root = json::parse(text, nullptr, false);
  if (!root.is_object()) return {};
  const auto current = root.find("current");
  if (current == root.end() || !current->is_object()) return {};
  const auto temperature = number_of(*current, "temperature_2m"), code = number_of(*current, "weather_code");
  if (!temperature || !code) return {};
  const auto or_zero = [](const std::optional<double> &value) { return value.value_or(0); };
  Forecast out;
  out.now = {.time = static_cast<std::int64_t>(or_zero(number_of(*current, "time"))),
             .temperature = *temperature,
             .code = whole(*code),
             .day = number_of(*current, "is_day").value_or(1) != 0};
  out.feels = number_of(*current, "apparent_temperature").value_or(*temperature);
  out.wind = or_zero(number_of(*current, "wind_speed_10m"));
  out.humidity = whole(or_zero(number_of(*current, "relative_humidity_2m")));
  out.utc_offset = whole(or_zero(number_of(root, "utc_offset_seconds")));
  if (const auto hourly = root.find("hourly"); hourly != root.end() && hourly->is_object()) {
    const std::size_t count = times_in(*hourly);
    const auto time = numbers_of(*hourly, "time", count), degrees = numbers_of(*hourly, "temperature_2m", count),
               codes = numbers_of(*hourly, "weather_code", count), day = numbers_of(*hourly, "is_day", count),
               rain = numbers_of(*hourly, "precipitation_probability", count);
    for (std::size_t i = 0; i < count; ++i)
      out.hours.push_back({static_cast<std::int64_t>(time[i]), degrees[i], whole(codes[i]), day[i] != 0,
                           whole(rain[i])});
  }
  if (const auto daily = root.find("daily"); daily != root.end() && daily->is_object()) {
    const std::size_t count = times_in(*daily);
    const auto time = numbers_of(*daily, "time", count), codes = numbers_of(*daily, "weather_code", count),
               low = numbers_of(*daily, "temperature_2m_min", count),
               high = numbers_of(*daily, "temperature_2m_max", count),
               rain = numbers_of(*daily, "precipitation_probability_max", count);
    for (std::size_t i = 0; i < count; ++i)
      out.days.push_back({static_cast<std::int64_t>(time[i]), whole(codes[i]), low[i], high[i], whole(rain[i])});
  }
  return out;
}

// The codes are those of WMO table 4677 that Open-Meteo uses.
std::string weather_text(int code) {
  switch (code) {
    case 0: return _("Clear sky");
    case 1: return _("Mostly clear");
    case 2: return _("Partly cloudy");
    case 3: return _("Overcast");
    case 45: case 48: return _("Fog");
    case 51: case 53: case 55: return _("Drizzle");
    case 56: case 57: case 66: case 67: return _("Freezing rain");
    case 61: return _("Light rain");
    case 63: return _("Rain");
    case 65: return _("Heavy rain");
    case 71: return _("Light snow");
    case 73: case 77: return _("Snow");
    case 75: return _("Heavy snow");
    case 80: case 81: case 82: return _("Showers");
    case 85: case 86: return _("Snow showers");
    case 95: return _("Thunderstorm");
    case 96: case 99: return _("Thunderstorm with hail");
    default: return _("Unknown weather");
  }
}

std::vector<const char *> weather_icons(int code, bool day) {
  if (code <= 1) return day ? std::vector{"weather-clear"} : std::vector{"weather-clear-night", "weather-clear"};
  if (code == 2)
    return day ? std::vector{"weather-few-clouds"} : std::vector{"weather-few-clouds-night", "weather-few-clouds"};
  if (code == 3) return {"weather-overcast", "weather-many-clouds", "weather-clouds"};
  if (code == 45 || code == 48) return {"weather-fog", "weather-mist"};
  if (code == 56 || code == 57 || code == 66 || code == 67)
    return {"weather-freezing-rain", "weather-snow-rain", "weather-showers"};
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return {"weather-snow", "weather-snow-scattered"};
  if (code >= 95) return {"weather-storm", "weather-storm-day"};
  if (code <= 55 || code == 61) return {"weather-showers-scattered", "weather-showers"};
  return {"weather-showers", "weather-showers-scattered"};
}

std::string temperature_text(double celsius, bool fahrenheit) {
  const double degrees = fahrenheit ? celsius * 9 / 5 + 32 : celsius;
  return std::to_string(whole(degrees)) + "°";
}

std::string wind_text(double kmh, bool miles) {
  constexpr double kMile = 1.609344;  // km
  std::array<char, 64> text{};
  const int written = std::snprintf(text.data(), text.size(), miles ? _("%d mph") : _("%d km/h"),
                                    whole(miles ? kmh / kMile : kmh));
  return written > 0 && static_cast<std::size_t>(written) < text.size() ? text.data() : std::string();
}

}  // namespace nde
