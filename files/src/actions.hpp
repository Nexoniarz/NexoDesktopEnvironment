// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What a window of the file manager can do, and the keys for it. No toolkit.
#pragma once

#include <array>
#include <vector>

#include "shortcuts.hpp"

namespace nexo {

enum class Action {
  NewTab, NewWindow, ReopenTab, CloseTab, CloseWindow, NextTab, PreviousTab, Split, OtherSide, Preferences,
  Open, OpenInTab, NewFolder, NewFile, Terminal, Properties,
  Undo, Redo, Cut, Copy, Paste, MoveTo, CopyTo, Rename, Trash, Delete, SelectAll, InvertSelection,
  Back, Forward, Up, Home, Computer, Address, Search, Bookmark, Reload,
  Icons, List, Beside, Hidden, SidePane, Larger, Smaller, UsualSize,
  Count
};
constexpr std::size_t kActions = static_cast<std::size_t>(Action::Count);

struct ActionInfo {
  Action action;
  const char *name;     // in the configuration
  const char *title;    // to be translated
  const char *section;  // where the preferences show it; to be translated
  const char *keys;     // as they are at first, with spaces between
};
const std::vector<ActionInfo> &actions();

using Shortcuts = std::array<std::vector<nde::Shortcut>, kActions>;
Shortcuts first_shortcuts();

}  // namespace nexo
