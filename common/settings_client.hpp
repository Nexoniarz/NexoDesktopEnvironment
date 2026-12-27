// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The desktop's settings, as nexo-settingsd has them. Every program that
// shows or follows one uses this, so all of them always agree.
#pragma once

#include <functional>
#include <memory>

#include "objects.hpp"

namespace nde {

constexpr const char *kSettingsService = "org.nexodesktop.Settings";  // and its interface
constexpr const char *kSettingsPath = "/org/nexodesktop/Settings";
constexpr const char *kDoNotDisturb = "DoNotDisturb";
constexpr const char *kNightLight = "NightLight";
constexpr const char *kNightLightTemperature = "NightLightTemperature";

class SettingsClient {
 public:
  explicit SettingsClient(std::function<void()> changed);

  bool available() const { return !values_.empty(); }
  bool on(const char *name) const { return get<bool>(values_, name); }
  void set(const char *name, bool value);

 private:
  bool handle(DBusMessage *message);
  void load();

  std::function<void()> changed_;
  Properties values_;
  std::string owner_;
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
