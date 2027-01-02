// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the user has chosen for the file manager. No toolkit.
#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "actions.hpp"
#include "listing.hpp"

namespace nexo {

enum class Layout { Icons, List, Beside };  // the last: icons with the names beside them
enum class Pictures { Everywhere, Local, Never };  // which files are shown as what they are
enum class Dates { Plain, Relative, Long, Own };
enum class Scripts { Never, Ask, Run };  // whether opening a script runs it

// How a folder is shown.
struct Look {
  Layout layout = Layout::Icons;
  Sort sort = Sort::Name;
  bool backwards = false;
  int zoom = 2;  // of kIconSizes
  bool operator==(const Look &) const = default;
};
constexpr std::array<int, 6> kIconSizes{32, 44, 56, 72, 96, 128};

struct Options {
  static constexpr int kMostPictureSize = 4096;  // MiB
  static constexpr int kLeastSideIcon = 16, kMostSideIcon = 32;

  Look look;  // of folders without one of their own
  bool hidden = false;
  bool own_looks = false;  // each folder keeps its own
  bool folders_first = true;
  bool binary_sizes = true;  // MiB, and not MB
  Pictures pictures = Pictures::Local;
  int picture_size = 40;  // MiB of the largest file; 0: any
  bool picture_frames = false;
  Dates dates = Dates::Plain;
  std::string own_date = "%d.%m.%Y %H:%M";
  bool window_icon = false;  // that of the folder, and not of the program

  bool side_pane = true, side_symbols = true;
  int side_icon = 18;

  bool single_click = false;
  bool middle_opens_tab = true;
  bool one_program = false;  // started again, it opens tabs in the window that is there
  bool full_paths = false;   // on the tabs
  bool keep_tabs = false;    // for the next start
  bool offer_delete = true;

  bool in_parts = false, verify = false;  // when copying
  bool search_below = true;
  Scripts scripts = Scripts::Never;

  Shortcuts shortcuts = first_shortcuts();
  bool operator==(const Options &) const = default;
};

Options read_options(const std::filesystem::path &file);
std::string options_text(const Options &options);

using Looks = std::map<std::filesystem::path, Look>;
Looks read_looks(const std::filesystem::path &file);
std::string looks_text(const Looks &looks);

}  // namespace nexo
