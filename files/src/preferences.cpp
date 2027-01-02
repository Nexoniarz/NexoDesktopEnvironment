// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "preferences.hpp"

#include <cstring>
#include <ctime>

#include "file_view.hpp"
#include "i18n.hpp"

namespace nexo {

Preferences::Preferences(Options &options, std::function<void()> changed)
    : OptionsWindow(_("File Manager Preferences"), "nexo-files", std::move(changed)), options_(options) {
  lone_keys_ = true;
  show_pages({{_("View"), [this] { fill_view(); }},
              {_("Side"), [this] { fill_side(); }},
              {_("Behaviour"), [this] { fill_behaviour(); }},
              {_("More"), [this] { fill_more(); }},
              {_("Shortcuts"), [this] { fill_shortcuts(); }}});
}

void Preferences::fill_view() {
  add_heading(_("Folders"));
  add_menu(_("Show files"), {_("As icons"), _("As a list"), _("As icons with the names beside")}, options_.look.layout);
  std::vector<std::string> sizes;
  for (const int size : kIconSizes) sizes.push_back(std::to_string(size));
  add_menu(_("Size of the icons, in pixels"), sizes, options_.look.zoom);
  add_switch(_("Each folder keeps its own view"), options_.own_looks);
  add_switch(_("Folders before files"), options_.folders_first);
  add_switch(_("Hidden files"), options_.hidden);
  add_switch(_("Sizes in steps of 1024 (MiB)"), options_.binary_sizes);
  add_heading(_("Pictures"));
  add_menu(_("Show pictures as what they are"), {_("Always"), _("Not in the network"), _("Never")}, options_.pictures);
  add_number(_("Largest file for that, in MiB (0: any)"), 0, Options::kMostPictureSize, 10, options_.picture_size);
  add_switch(_("With a frame around them"), options_.picture_frames);
  add_heading(_("Dates"));
  Options with = options_;
  const auto shown = [&with](Dates dates) {
    with.dates = dates;
    use_texts_of(with);
    return time_text(static_cast<std::int64_t>(std::time(nullptr)));
  };
  const std::vector<std::string> dates{shown(Dates::Plain), shown(Dates::Relative), shown(Dates::Long), _("My own")};
  use_texts_of(options_);
  add_menu(_("Format"), dates, static_cast<int>(options_.dates), [this](int i) {
    options_.dates = static_cast<Dates>(i);
    refill();
  });
  if (options_.dates == Dates::Own)
    add_line(_("My own format"), _("As for the program date: %d.%m.%Y %H:%M"), options_.own_date,
             [this](std::string text) { options_.own_date = std::move(text); });
  add_heading(_("Window"));
  add_switch(_("The icon of the folder is that of the window"), options_.window_icon);
}

void Preferences::fill_side() {
  add_heading(_("Places at the left"));
  add_switch(_("Show them"), options_.side_pane);
  add_number(_("Size of the icons, in pixels"), Options::kLeastSideIcon, Options::kMostSideIcon, 2, options_.side_icon);
  add_switch(_("Simple icons, in the colour of the text"), options_.side_symbols);
}

void Preferences::fill_behaviour() {
  add_heading(_("Opening"));
  add_menu(_("Files and folders open with"), {_("Two clicks"), _("One click")}, options_.single_click);
  add_heading(_("Tabs and windows"));
  add_switch(_("The middle button opens a folder in a new tab"), options_.middle_opens_tab);
  add_switch(_("When started again, open a tab in the window that is there"), options_.one_program);
  add_switch(_("The whole path on the tabs"), options_.full_paths);
  add_switch(_("Open the tabs of the last time at the start"), options_.keep_tabs);
  add_heading(_("Menus"));
  add_switch(_("Offer to delete files forever"), options_.offer_delete);
}

void Preferences::fill_more() {
  add_heading(_("Copying"));
  add_switch(_("Give a file its name only when it is complete"), options_.in_parts);
  add_switch(_("Read each copy again and compare it"), options_.verify);
  add_heading(_("Searching"));
  add_switch(_("Also in the folders below"), options_.search_below);
  add_heading(_("Safety"));
  add_menu(_("Opening a script or a program"), {_("Never runs it"), _("Asks"), _("Runs it")}, options_.scripts);
}

void Preferences::fill_shortcuts() {
  const char *section = "";
  for (const ActionInfo &info : actions()) {
    if (std::strcmp(section, info.section) != 0) add_heading(_(info.section));
    section = info.section;
    const auto action = static_cast<std::size_t>(info.action);
    add_shortcut(_(info.title), options_.shortcuts[action], nde::parse_shortcuts(info.keys),
                 [this, action](const std::vector<nde::Shortcut> &keys) { nde::give_keys(options_.shortcuts, action, keys); });
  }
  add_button(_("All shortcuts as at first"), [this] {
    options_.shortcuts = first_shortcuts();
    changed_();
    refill();
  });
}

}  // namespace nexo
