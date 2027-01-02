// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "actions.hpp"

// Marks a text for the translators where it can't be translated yet.
#define N_(text) text

namespace nexo {

const std::vector<ActionInfo> &actions() {
  constexpr const char *kTabs = N_("Tabs and windows"), *kSplits = N_("Split terminals"), *kText = N_("Text"),
                       *kScrolling = N_("Scrolling"), *kView = N_("View");
  static const std::vector<ActionInfo> all{
      {Action::NewTab, "new-tab", N_("New Tab"), kTabs, "Ctrl+Shift+T"},
      {Action::NewWindow, "new-window", N_("New Window"), kTabs, "Ctrl+Shift+N"},
      {Action::ReopenTab, "reopen-tab", N_("Open the Closed Tab Again"), kTabs, "Ctrl+Shift+D"},
      {Action::CloseTerminal, "close-terminal", N_("Close the Terminal"), kTabs, "Ctrl+Shift+W"},
      {Action::CloseTab, "close-tab", N_("Close the Tab"), kTabs, ""},
      {Action::CloseOthers, "close-other-tabs", N_("Close the Other Tabs"), kTabs, ""},
      {Action::CloseWindow, "close-window", N_("Close the Window"), kTabs, "Ctrl+Shift+Q"},
      {Action::NextTab, "next-tab", N_("Next Tab"), kTabs, "Ctrl+Page_Down Ctrl+Tab"},
      {Action::PreviousTab, "previous-tab", N_("Previous Tab"), kTabs, "Ctrl+Page_Up Ctrl+Shift+Tab"},
      {Action::MoveTabRight, "move-tab-right", N_("Move the Tab Right"), kTabs, "Ctrl+Shift+Page_Down"},
      {Action::MoveTabLeft, "move-tab-left", N_("Move the Tab Left"), kTabs, "Ctrl+Shift+Page_Up"},
      {Action::Tab1, "tab-1", N_("Tab 1"), kTabs, "Alt+1"},
      {Action::Tab2, "tab-2", N_("Tab 2"), kTabs, "Alt+2"},
      {Action::Tab3, "tab-3", N_("Tab 3"), kTabs, "Alt+3"},
      {Action::Tab4, "tab-4", N_("Tab 4"), kTabs, "Alt+4"},
      {Action::Tab5, "tab-5", N_("Tab 5"), kTabs, "Alt+5"},
      {Action::Tab6, "tab-6", N_("Tab 6"), kTabs, "Alt+6"},
      {Action::Tab7, "tab-7", N_("Tab 7"), kTabs, "Alt+7"},
      {Action::Tab8, "tab-8", N_("Tab 8"), kTabs, "Alt+8"},
      {Action::Tab9, "tab-9", N_("Tab 9"), kTabs, "Alt+9"},
      {Action::SplitRight, "split-right", N_("Split to the Right"), kSplits, "Ctrl+Shift+E"},
      {Action::SplitDown, "split-down", N_("Split Below"), kSplits, "Ctrl+Shift+O"},
      {Action::GoLeft, "go-left", N_("Go Left"), kSplits, "Alt+Left"},
      {Action::GoRight, "go-right", N_("Go Right"), kSplits, "Alt+Right"},
      {Action::GoUp, "go-up", N_("Go Up"), kSplits, "Alt+Up"},
      {Action::GoDown, "go-down", N_("Go Down"), kSplits, "Alt+Down"},
      {Action::NextTerminal, "next-terminal", N_("Next Terminal"), kSplits, "Ctrl+Shift+P"},
      {Action::GrowLeft, "move-border-left", N_("Move the Border Left"), kSplits, "Ctrl+Shift+Left"},
      {Action::GrowRight, "move-border-right", N_("Move the Border Right"), kSplits, "Ctrl+Shift+Right"},
      {Action::GrowUp, "move-border-up", N_("Move the Border Up"), kSplits, "Ctrl+Shift+Up"},
      {Action::GrowDown, "move-border-down", N_("Move the Border Down"), kSplits, "Ctrl+Shift+Down"},
      {Action::Maximise, "maximise-terminal", N_("Only This Terminal"), kSplits, "Ctrl+Shift+X"},
      {Action::Copy, "copy", N_("Copy"), kText, "Ctrl+Shift+C"},
      {Action::Paste, "paste", N_("Paste"), kText, "Ctrl+Shift+V"},
      {Action::PasteSelection, "paste-selection", N_("Paste What Is Marked"), kText, "Shift+Insert"},
      {Action::SelectAll, "select-all", N_("Select All"), kText, "Ctrl+Shift+A"},
      {Action::Find, "find", N_("Search..."), kText, "Ctrl+Shift+F"},
      {Action::FindNext, "find-next", N_("Search Further Down"), kText, "Ctrl+Shift+G"},
      {Action::FindPrevious, "find-previous", N_("Search Further Up"), kText, "Ctrl+Shift+H"},
      {Action::ClearHistory, "clear-history", N_("Clear the History"), kText, ""},
      {Action::Reset, "reset", N_("Reset the Terminal"), kText, ""},
      {Action::PageUp, "page-up", N_("One Page Up"), kScrolling, "Shift+Page_Up"},
      {Action::PageDown, "page-down", N_("One Page Down"), kScrolling, "Shift+Page_Down"},
      {Action::LineUp, "line-up", N_("One Line Up"), kScrolling, ""},
      {Action::LineDown, "line-down", N_("One Line Down"), kScrolling, ""},
      {Action::Top, "top", N_("To the Top"), kScrolling, "Shift+Home"},
      {Action::Bottom, "bottom", N_("To the End"), kScrolling, "Shift+End"},
      {Action::Larger, "larger", N_("Larger Letters"), kView, "Ctrl+Plus Ctrl+Equal Ctrl+Shift+Equal Ctrl+KP_Plus"},
      {Action::Smaller, "smaller", N_("Smaller Letters"), kView, "Ctrl+Minus Ctrl+KP_Minus"},
      {Action::UsualSize, "usual-size", N_("Usual Size of the Letters"), kView, "Ctrl+0 Ctrl+KP_0"},
      {Action::FullScreen, "full-screen", N_("Full Screen"), kView, "F11"},
      {Action::MenuBar, "menu-bar", N_("Menu Bar"), kView, "Ctrl+Shift+M"},
      {Action::OpenFolder, "open-folder", N_("Open the Folder"), kView, ""},
      {Action::Preferences, "preferences", N_("Preferences..."), kView, ""},
  };
  return all;
}

Shortcuts first_shortcuts() {
  Shortcuts out;
  for (const ActionInfo &info : actions()) out[static_cast<std::size_t>(info.action)] = nde::parse_shortcuts(info.keys);
  return out;
}

std::optional<Action> action_for(const Shortcuts &shortcuts, const Shortcut &pressed) {
  const auto action = nde::action_with(shortcuts, pressed);
  return action ? std::optional(static_cast<Action>(*action)) : std::nullopt;
}

void give(Shortcuts &shortcuts, Action action, const std::vector<Shortcut> &keys) {
  nde::give_keys(shortcuts, static_cast<std::size_t>(action), keys);
}

}  // namespace nexo
