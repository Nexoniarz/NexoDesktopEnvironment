// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window with the user's choices; they are used as they are made.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "command.hpp"
#include "options.hpp"
#include "options_window.hpp"

namespace nexo {

class Preferences : public nde::OptionsWindow {
 public:
  Preferences(Options &options, std::function<void()> changed);

 private:
  void fill_general();
  void fill_look();
  void choose_picture();
  void fill_colours();
  void fill_behaviour();
  void fill_programs();
  void fill_shortcuts();

  // More kinds of rows.
  struct OwnColour {
    std::uint32_t now;  // of the set that is used
    std::uint32_t *own;
  };
  void add_colours(const char *text, const std::vector<OwnColour> &colours);
  void add_optional(const char *text, std::optional<std::uint32_t> &value, std::uint32_t otherwise);

  Options &options_;
  std::unique_ptr<nde::Command> file_window_;
};

}  // namespace nexo
