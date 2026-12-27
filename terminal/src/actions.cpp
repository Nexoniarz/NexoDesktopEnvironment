// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "actions.hpp"

#include <algorithm>
#include <charconv>

// Marks a text for the translators where it can't be translated yet.
#define N_(text) text

namespace nexo {

namespace {

struct KeyName {
  int key;
  const char *name;
};

// Keysyms, from X11/keysymdef.h. Letters and digits are their own names.
constexpr KeyName kNames[] = {
    {0xff09, "Tab"},       {0xff0d, "Return"}, {0xff1b, "Escape"}, {0xff08, "BackSpace"}, {0xff63, "Insert"},
    {0xffff, "Delete"},    {0xff50, "Home"},   {0xff57, "End"},    {0xff55, "Page_Up"},   {0xff56, "Page_Down"},
    {0xff51, "Left"},      {0xff53, "Right"},  {0xff52, "Up"},     {0xff54, "Down"},      {' ', "Space"},
    {0xffab, "KP_Plus"},   {0xffad, "KP_Minus"}, {0xffb0, "KP_0"}, {0xff8d, "KP_Enter"},  {'+', "Plus"},
    {'-', "Minus"},        {'=', "Equal"},     {',', "Comma"},     {'.', "Period"}};
constexpr int kF1 = 0xffbe, kLastF = 24;

char small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, {}, small, small);
}

int key_of(std::string_view name) {
  for (const KeyName &known : kNames)
    if (same(name, known.name)) return known.key;
  if (name.size() == 1 && name[0] > ' ' && name[0] < 0x7f) return small(name[0]);
  int number = 0;
  const char *const end = name.data() + name.size();
  if (name.size() < 2 || small(name[0]) != 'f') return 0;
  const auto [at, error] = std::from_chars(name.data() + 1, end, number);
  return error == std::errc() && at == end && number >= 1 && number <= kLastF ? kF1 + number - 1 : 0;
}

}  // namespace

std::optional<Shortcut> parse_shortcut(std::string_view text) {
  Shortcut out;
  for (std::size_t plus = text.find('+'); plus != std::string_view::npos && plus > 0 && plus + 1 < text.size();
       plus = text.find('+')) {
    const std::string_view held = text.substr(0, plus);
    if (same(held, "Ctrl")) out.control = true;
    else if (same(held, "Shift")) out.shift = true;
    else if (same(held, "Alt")) out.alt = true;
    else return std::nullopt;
    text.remove_prefix(plus + 1);
  }
  out.key = key_of(text);
  if (out.key == 0) return std::nullopt;
  return out;
}

std::string text_of(const Shortcut &shortcut) {
  std::string out;
  if (shortcut.control) out += "Ctrl+";
  if (shortcut.shift) out += "Shift+";
  if (shortcut.alt) out += "Alt+";
  for (const KeyName &known : kNames)
    if (known.key == shortcut.key) return out + known.name;
  if (shortcut.key >= kF1 && shortcut.key < kF1 + kLastF) return out + "F" + std::to_string(shortcut.key - kF1 + 1);
  if (shortcut.key <= ' ' || shortcut.key >= 0x7f) return {};
  const char c = static_cast<char>(shortcut.key);
  return out + (c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
}

bool fits(const Shortcut &shortcut) {
  if (text_of(shortcut).empty()) return false;
  if (shortcut.control || shortcut.alt) return true;
  if (shortcut.key >= kF1 && shortcut.key < kF1 + kLastF) return true;
  constexpr int kInsert = 0xff63, kHome = 0xff50, kEnd = 0xff57;  // and the arrows and pages between
  return shortcut.shift && (shortcut.key == kInsert || (shortcut.key >= kHome && shortcut.key <= kEnd));
}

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

std::vector<Shortcut> parse_shortcuts(std::string_view text) {
  std::vector<Shortcut> out;
  while (!text.empty()) {
    const std::string_view one = text.substr(0, text.find(' '));
    text.remove_prefix(std::min(one.size() + 1, text.size()));
    if (const auto shortcut = parse_shortcut(one)) out.push_back(*shortcut);
  }
  return out;
}

std::string text_of(const std::vector<Shortcut> &shortcuts) {
  std::string out;
  for (const Shortcut &one : shortcuts) out += (out.empty() ? "" : " ") + text_of(one);
  return out;
}

Shortcuts first_shortcuts() {
  Shortcuts out;
  for (const ActionInfo &info : actions()) out[static_cast<std::size_t>(info.action)] = parse_shortcuts(info.keys);
  return out;
}

std::optional<Action> action_for(const Shortcuts &shortcuts, Shortcut pressed) {
  if (pressed.key >= 'A' && pressed.key <= 'Z') pressed.key += 'a' - 'A';
  for (std::size_t i = 0; i < shortcuts.size(); ++i)
    if (std::ranges::find(shortcuts[i], pressed) != shortcuts[i].end()) return static_cast<Action>(i);
  return std::nullopt;
}

void give(Shortcuts &shortcuts, Action action, Shortcut key) {
  for (std::vector<Shortcut> &keys : shortcuts) std::erase(keys, key);
  shortcuts[static_cast<std::size_t>(action)] = {key};
}

}  // namespace nexo
