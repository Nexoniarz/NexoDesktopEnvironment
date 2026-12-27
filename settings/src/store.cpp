// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "store.hpp"

#include <algorithm>
#include <charconv>

#include "lines.hpp"

namespace nde {

namespace {

// In kelvin: from candle light to daylight, which changes nothing.
constexpr std::uint32_t kWarmest = 2000, kDaylight = 6500, kEvening = 4000;

}  // namespace

Store::Store(std::filesystem::path file)
    : file_(std::move(file)),
      settings_{{"DoNotDisturb", "do-not-disturb", false},
                {"NightLight", "night-light", false},
                {"NightLightTemperature", "night-light-temperature", kEvening, kWarmest,
                 kDaylight}} {}

void Store::load() {
  read_lines(file_, [this](std::string_view key, const std::string &text) {
    const auto it = std::ranges::find(settings_, key, &Setting::key);
    if (it == settings_.end()) return;
    if (std::holds_alternative<bool>(it->value)) {
      if (text == "yes" || text == "no") it->value = text == "yes";
      return;
    }
    std::uint32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error == std::errc() && end == text.data() + text.size() && number >= it->least &&
        number <= it->most)
      it->value = number;
  });
}

const Store::Setting *Store::find(const std::string &name) const {
  const auto it = std::ranges::find(settings_, name, &Setting::name);
  return it == settings_.end() ? nullptr : &*it;
}

bool Store::on(const std::string &name) const {
  const Setting *setting = find(name);
  const bool *value = setting ? std::get_if<bool>(&setting->value) : nullptr;
  return value && *value;
}

std::uint32_t Store::number(const std::string &name) const {
  const Setting *setting = find(name);
  const std::uint32_t *value = setting ? std::get_if<std::uint32_t>(&setting->value) : nullptr;
  return value ? *value : 0;
}

Store::Result Store::set(const std::string &name, const Value &value) {
  const auto it = std::ranges::find(settings_, name, &Setting::name);
  if (it == settings_.end()) return Result::Unknown;
  if (it->value.index() != value.index()) return Result::Wrong;
  if (const auto *number = std::get_if<std::uint32_t>(&value))
    if (*number < it->least || *number > it->most) return Result::Wrong;
  if (it->value == value) return Result::Same;
  it->value = value;
  std::string text = "# The settings of the Nexo Desktop Environment, written by nexo-settingsd.\n";
  for (const Setting &s : settings_) {
    text += s.key + "=";
    if (const bool *on = std::get_if<bool>(&s.value)) text += *on ? "yes" : "no";
    else text += std::to_string(std::get<std::uint32_t>(s.value));
    text += "\n";
  }
  return write_file(file_, text) ? Result::Changed : Result::NotSaved;
}

}  // namespace nde
