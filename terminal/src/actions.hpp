// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What the window can do, and the keys for it. Without the toolkit; the
// numbers of the keys are those of X, which NTK uses too.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

struct Shortcut {
  int key = 0;  // a keysym, small letters
  bool control = false, shift = false, alt = false;
  bool operator==(const Shortcut &) const = default;
};
// "Ctrl+Shift+T"; nullopt if it isn't one. Not translated: it is for the configuration.
std::optional<Shortcut> parse_shortcut(std::string_view text);
std::string text_of(const Shortcut &shortcut);
// Not a key that is needed for writing.
bool fits(const Shortcut &shortcut);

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
std::vector<Shortcut> parse_shortcuts(std::string_view text);
std::string text_of(const std::vector<Shortcut> &shortcuts);
std::optional<Action> action_for(const Shortcuts &shortcuts, Shortcut pressed);
// An action gets this key, and every other one loses it.
void give(Shortcuts &shortcuts, Action action, Shortcut key);

}  // namespace nexo
