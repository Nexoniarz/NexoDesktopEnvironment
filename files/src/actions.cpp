// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "actions.hpp"

// Marks a text for the translators where it can't be translated yet.
#define N_(text) text

namespace nexo {

const std::vector<ActionInfo> &actions() {
  constexpr const char *kWindow = N_("Tabs and windows"), *kFiles = N_("Files"), *kGo = N_("Places"), *kView = N_("View");
  static const std::vector<ActionInfo> all{
      {Action::NewTab, "new-tab", N_("New tab"), kWindow, "Ctrl+T"},
      {Action::NewWindow, "new-window", N_("New window"), kWindow, "Ctrl+N"},
      {Action::ReopenTab, "reopen-tab", N_("Open the closed tab again"), kWindow, "Ctrl+Shift+T"},
      {Action::CloseTab, "close-tab", N_("Close the tab"), kWindow, "Ctrl+W"},
      {Action::CloseWindow, "close-window", N_("Close the window"), kWindow, "Ctrl+Q Ctrl+Shift+W"},
      {Action::NextTab, "next-tab", N_("Next tab"), kWindow, "Ctrl+Page_Down Ctrl+Tab"},
      {Action::PreviousTab, "previous-tab", N_("Previous tab"), kWindow, "Ctrl+Page_Up Ctrl+Shift+Tab"},
      {Action::Split, "split", N_("Two folders side by side"), kWindow, "F3"},
      {Action::OtherSide, "other-side", N_("To the other side"), kWindow, "F6"},
      {Action::Preferences, "preferences", N_("Preferences…"), kWindow, "Ctrl+Comma"},
      {Action::Open, "open", N_("Open"), kFiles, "Ctrl+O Alt+Down"},
      {Action::OpenInTab, "open-in-tab", N_("Open in a new tab"), kFiles, "Ctrl+Shift+O"},
      {Action::NewFolder, "new-folder", N_("New folder"), kFiles, "Ctrl+Shift+N"},
      {Action::NewFile, "new-file", N_("New empty file"), kFiles, ""},
      {Action::Terminal, "terminal", N_("Open a terminal here"), kFiles, "F4"},
      {Action::Properties, "properties", N_("Properties"), kFiles, "Alt+Return Alt+KP_Enter"},
      {Action::Undo, "undo", N_("Undo"), kFiles, "Ctrl+Z"},
      {Action::Redo, "redo", N_("Do it again"), kFiles, "Ctrl+Shift+Z Ctrl+Y"},
      {Action::Cut, "cut", N_("Cut"), kFiles, "Ctrl+X"},
      {Action::Copy, "copy", N_("Copy"), kFiles, "Ctrl+C"},
      {Action::Paste, "paste", N_("Paste"), kFiles, "Ctrl+V"},
      {Action::MoveTo, "move-to", N_("Move to…"), kFiles, "Ctrl+Shift+X"},
      {Action::CopyTo, "copy-to", N_("Copy to…"), kFiles, "Ctrl+Shift+C"},
      {Action::Rename, "rename", N_("Rename…"), kFiles, "F2"},
      {Action::Trash, "trash", N_("Move to the trash"), kFiles, "Delete"},
      {Action::Delete, "delete", N_("Delete forever…"), kFiles, "Shift+Delete"},
      {Action::SelectAll, "select-all", N_("Select all"), kFiles, "Ctrl+A"},
      {Action::InvertSelection, "invert-selection", N_("Select the others instead"), kFiles, "Ctrl+Shift+I"},
      {Action::Back, "back", N_("Back"), kGo, "Alt+Left"},
      {Action::Forward, "forward", N_("Forward"), kGo, "Alt+Right"},
      {Action::Up, "up", N_("To the folder above"), kGo, "Alt+Up BackSpace"},
      {Action::Home, "home", N_("Home"), kGo, "Alt+Home"},
      {Action::Computer, "computer", N_("Computer"), kGo, ""},
      {Action::Address, "address", N_("Type a path or an address"), kGo, "Ctrl+L"},
      {Action::Search, "search", N_("Search"), kGo, "Ctrl+F"},
      {Action::Bookmark, "bookmark", N_("In the list at the left"), kGo, "Ctrl+D"},
      {Action::Reload, "reload", N_("Read the folder again"), kGo, "F5 Ctrl+R"},
      {Action::Icons, "icons", N_("As icons"), kView, "Ctrl+1"},
      {Action::List, "list", N_("As a list"), kView, "Ctrl+2"},
      {Action::Beside, "beside", N_("As icons with the names beside"), kView, "Ctrl+3"},
      {Action::Hidden, "hidden", N_("Hidden files"), kView, "Ctrl+H"},
      {Action::SidePane, "side-pane", N_("Places at the left"), kView, "F9"},
      {Action::Larger, "larger", N_("Larger icons"), kView, "Ctrl+Plus Ctrl+Equal Ctrl+Shift+Equal Ctrl+KP_Plus"},
      {Action::Smaller, "smaller", N_("Smaller icons"), kView, "Ctrl+Minus Ctrl+KP_Minus"},
      {Action::UsualSize, "usual-size", N_("Usual size of the icons"), kView, "Ctrl+0 Ctrl+KP_0"},
  };
  return all;
}

Shortcuts first_shortcuts() {
  Shortcuts out;
  for (const ActionInfo &info : actions()) out[static_cast<std::size_t>(info.action)] = nde::parse_shortcuts(info.keys);
  return out;
}

}  // namespace nexo
