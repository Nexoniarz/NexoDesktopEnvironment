// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The user's choices, in ~/.config/nexo/terminal.conf.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "actions.hpp"
#include "keys.hpp"
#include "vt/terminal.hpp"

namespace nexo {

enum class TitleFrom { Program, ProgramFirst, OwnFirst, Own };  // what stands in the title
enum class ScrollBar { Sometimes, Shown, Hidden };
enum class Ground { Colour, SeeThrough, Picture };
enum class RightClick { Menu, Paste };

struct Options {
  // General
  std::string title;  // empty: "Terminal"
  TitleFrom title_from = TitleFrom::Program;
  bool login_shell = false;
  std::string command, folder;  // instead of the shell; where new windows begin
  bool scroll_on_output = false, scroll_on_key = true;
  ScrollBar scroll_bar = ScrollBar::Sometimes;
  int history = 10000;  // lines
  vt::CursorForm cursor = vt::CursorForm::Block;
  bool cursor_blinks = false;
  bool copy_on_select = false, ask_before_paste = true;

  // Look
  std::string font = "monospace";
  int font_size = 11;                       // points
  int letter_width = 100, letter_height = 100;  // percent of what the font says
  bool bold = true, ligatures = true, text_blinks = true;
  Ground ground = Ground::Colour;
  int opacity = 85;  // percent, for the two others
  std::string picture;
  bool menu_bar = true, border = true, maximised = false, always_tabs = false;
  int columns = 100, rows = 28;

  // Colours; the names of the sets are in colours.hpp.
  std::string colours = "auto";
  std::uint32_t text = 0xe6e6e8, own_ground = 0x101114, cursor_colour = 0x5aa2ff;  // of the user's own set
  std::array<std::uint32_t, 16> palette{0x2a2c31, 0xff6b6b, 0x5fd38a, 0xf2c14e, 0x5aa2ff, 0xc792ea, 0x4fd0d6, 0xc9cbd1,
                                        0x6b6f78, 0xff8f8f, 0x86e6a8, 0xffd97a, 0x8abfff, 0xdcb2f5, 0x7fe5ea, 0xffffff};
  std::optional<std::uint32_t> cursor_text, selection, selection_text, bold_text;  // nothing: as it fits
  bool bright_bold = false;

  // Programs
  EraseKey backspace = EraseKey::Delete, delete_key = EraseKey::Sequence;
  vt::Habits habits;

  // Behaviour
  bool middle_closes_tabs = true, links_on_hover = false, hide_pointer = false, tab_beside = false;
  bool bell_sounds = false, bell_flashes = false;
  RightClick right_click = RightClick::Menu;

  Shortcuts shortcuts = first_shortcuts();

  static constexpr int kSmallest = 5, kLargest = 72, kMostHistory = 1000000;
  static constexpr int kLeastSpace = 50, kMostSpace = 200, kLeastOpacity = 10;
  static constexpr int kLeastColumns = 20, kMostColumns = 500, kLeastRows = 4, kMostRows = 300;

  void load();        // what is missing or wrong stays as it is
  bool save() const;
};

}  // namespace nexo
