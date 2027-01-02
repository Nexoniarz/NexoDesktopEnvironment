// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the window can do, and the keys for it. Without the toolkit.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "shortcuts.hpp"

namespace nexo {

enum class Action {
  NewTab, NewWindow, ReopenTab, CloseTerminal, CloseTab, CloseOthers, CloseWindow,
  NextTab, PreviousTab, MoveTabRight, MoveTabLeft,
  SplitRight, SplitDown, GoLeft, GoRight, GoUp, GoDown, NextTerminal,
  GrowLeft, GrowRight, GrowUp, GrowDown, Maximise,
  Copy, Paste, PasteSelection, SelectAll, Find, FindNext, FindPrevious,
  PageUp, PageDown, LineUp, LineDown, Top, Bottom,
  Larger, Smaller, UsualSize, FullScreen, MenuBar,
  ClearHistory, Reset, OpenFolder, Preferences,
  Tab1, Tab2, Tab3, Tab4, Tab5, Tab6, Tab7, Tab8, Tab9,
  Count
};
constexpr std::size_t kActions = static_cast<std::size_t>(Action::Count);

using nde::Shortcut;

struct ActionInfo {
  Action action;
  const char *name;     // in the configuration
  const char *title;    // to be translated
  const char *section;  // where the preferences show it; to be translated
  const char *keys;     // as they are at first, with spaces between
};
const std::vector<ActionInfo> &actions();

using Shortcuts = std::array<std::vector<Shortcut>, kActions>;
Shortcuts first_shortcuts();
std::optional<Action> action_for(const Shortcuts &shortcuts, const Shortcut &pressed);
// An action gets these keys, and every other one loses them.
void give(Shortcuts &shortcuts, Action action, const std::vector<Shortcut> &keys);

}  // namespace nexo
