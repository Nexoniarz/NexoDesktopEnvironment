// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// XSETTINGS: how GTK programs learn their theme, also while they run. What is
// not said there they take from their own settings.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <variant>

namespace nde {

using XSettingsValues = std::map<std::string, std::variant<std::string, std::int32_t>>;

// The property, in this computer's byte order.
std::string xsettings_text(const XSettingsValues &values, std::uint32_t serial);

class XSettings {
 public:
  XSettings();  // does nothing when another program does this already
  ~XSettings();
  XSettings(const XSettings &) = delete;
  XSettings &operator=(const XSettings &) = delete;

  void set(const XSettingsValues &values);

 private:
  unsigned long window_ = 0;
  std::uint32_t serial_ = 0;
};

}  // namespace nde
