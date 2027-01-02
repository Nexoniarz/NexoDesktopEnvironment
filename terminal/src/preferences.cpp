// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "preferences.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Color_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Switch.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <utility>

#include "colours.hpp"
#include "font.hpp"
#include "i18n.hpp"
#include "ask_for_files.hpp"

namespace nexo {

Preferences::Preferences(Options &options, std::function<void()> changed)
    : OptionsWindow(_("Terminal Preferences"), "nexo-terminal", std::move(changed)), options_(options) {
  show_pages({{_("General"), [this] { fill_general(); }},
              {_("Look"), [this] { fill_look(); }},
              {_("Colours"), [this] { fill_colours(); }},
              {_("Behaviour"), [this] { fill_behaviour(); }},
              {_("Programs"), [this] { fill_programs(); }},
              {_("Shortcuts"), [this] { fill_shortcuts(); }}});
}

void Preferences::add_colours(const char *text, const std::vector<OwnColour> &colours) {
  constexpr int kWide = 44, kBetween = 6;
  const int count = static_cast<int>(colours.size());
  add_name(text, kRoom - count * (kWide + kBetween));
  int x = kEdge + kRoom - count * (kWide + kBetween) + kBetween;
  for (const auto &[now, colour] : colours) {
    auto *key = new N_Color_Button(x, y_, kWide, kKey);
    key->copy_tooltip(text);
    key->show_code(false);
    key->rgb(now);
    key->on([this, key, colour = colour] {
      const bool other = options_.colours != "own";
      make_own(options_, N_Relief::theme() != RELIEF_LIGHT);
      *colour = key->rgb();
      changed_();
      if (other) refill();  // the menu says "My own" now
    });
    x += kWide + kBetween;
  }
  y_ += kKey + kGap;
}

void Preferences::add_optional(const char *text, std::optional<std::uint32_t> &value, std::uint32_t otherwise) {
  constexpr int kWide = 44;
  auto *own = new N_Switch(kEdge, y_, kRoom - kWide - kGap, kKey);
  auto *key = new N_Color_Button(kEdge + kRoom - kWide, y_, kWide, kKey);
  own->copy_label(text);
  own->value(value.has_value());
  key->copy_tooltip(text);
  key->show_code(false);
  key->rgb(value.value_or(otherwise));
  if (!value) key->deactivate();
  const auto use = [this, own, key, &value] {
    if (own->value()) {
      key->activate();
      value = key->rgb();
    } else {
      key->deactivate();
      value.reset();
    }
    changed_();
  };
  own->on(use);
  key->on(use);
  y_ += kKey + kGap;
}

// --- pages

void Preferences::fill_general() {
  add_heading(_("Title"));
  add_line(_("Own title"), _("For the window and its tabs"), options_.title, [this](std::string s) { options_.title = std::move(s); });
  add_menu(_("What the title shows"),
           {_("What the program says"), _("The program's, then my own"), _("My own, then the program's"), _("Only my own")},
           options_.title_from);
  add_heading(_("Command"));
  add_switch(_("Start the shell as a login shell"), options_.login_shell);
  add_line(_("Another command instead of the shell"), _("Empty: your shell"), options_.command,
           [this](std::string s) { options_.command = std::move(s); });
  add_line(_("Folder of new windows"), _("Empty: where the terminal was started"), options_.folder,
           [this](std::string s) { options_.folder = std::move(s); });
  add_heading(_("Scrolling"));
  add_switch(_("Go to the end when there is new text"), options_.scroll_on_output);
  add_switch(_("Go to the end when a key is pressed"), options_.scroll_on_key);
  add_menu(_("Scroll bar"), {_("While scrolling"), _("Always"), _("Never")}, options_.scroll_bar);
  add_number(_("Lines to remember"), 0, Options::kMostHistory, 1000, options_.history);
  add_heading(_("Cursor"));
  add_menu(_("Shape"), {_("Block"), _("Underline"), _("Bar")}, options_.cursor);
  add_switch(_("The cursor blinks"), options_.cursor_blinks);
  add_heading(_("Clipboard"));
  add_switch(_("Copy what is marked at once"), options_.copy_on_select);
  add_switch(_("Ask before pasting several lines"), options_.ask_before_paste);
}

void Preferences::choose_picture() {
  nde::FileQuestion question = nde::background_question(options_.picture);
  question.parent = nde::id_of(*this);
  file_window_ = nde::ask_for_files(question, [this](const nde::FileAnswer &answer, bool) {
    const auto old = std::move(file_window_);
    if (answer.files.empty()) return;
    options_.picture = answer.files[0].string();
    changed_();
    refill();
  });
}

void Preferences::fill_look() {
  add_heading(_("Letters"));
  std::vector<std::string> fonts = fixed_width_fonts();
  fonts.insert(fonts.begin(), "monospace");
  if (std::ranges::find(fonts, options_.font) == fonts.end()) fonts.push_back(options_.font);
  std::vector<std::string> shown = fonts;
  shown[0] = _("The system's");
  add_menu(_("Font"), shown, static_cast<int>(std::ranges::find(fonts, options_.font) - fonts.begin()),
           [this, fonts](int i) { options_.font = fonts.at(static_cast<std::size_t>(i)); });
  add_number(_("Size of the letters"), Options::kSmallest, Options::kLargest, 1, options_.font_size);
  add_percent(_("Width of a letter's place"), Options::kLeastSpace, Options::kMostSpace, options_.letter_width);
  add_percent(_("Height of a line"), Options::kLeastSpace, Options::kMostSpace, options_.letter_height);
  add_switch(_("Bold letters"), options_.bold);
  add_switch(_("Ligatures, if the font has them"), options_.ligatures);
  add_switch(_("Text may blink"), options_.text_blinks);
  add_heading(_("Background"));
  add_menu(_("Behind the letters"), {_("A colour"), _("See-through"), _("A picture")}, static_cast<int>(options_.ground),
           [this](int i) {
             options_.ground = static_cast<Ground>(i);
             if (options_.ground == Ground::Picture && options_.picture.empty()) choose_picture();
             refill();
           });
  if (options_.ground != Ground::Colour)
    add_percent(_("Strength of the colour"), Options::kLeastOpacity, 100, options_.opacity);
  if (options_.ground == Ground::Picture) {
    add_name(_("Picture"), kRoom - kField - kGap);
    auto *choose = new N_Button(kEdge + kRoom - kField, y_, kField, kKey);
    const std::string &file = options_.picture;
    choose->copy_label(file.empty() ? _("Choose a picture...") : file.substr(file.rfind('/') + 1).c_str());
    choose->align(NTK_ALIGN_CENTER | NTK_ALIGN_CLIP | NTK_ALIGN_INSIDE);
    choose->on([this] { choose_picture(); });
    y_ += kKey + kGap;
  }
  add_heading(_("Windows"));
  add_switch(_("Menu bar"), options_.menu_bar);
  add_switch(_("Show the tabs also when there is only one"), options_.always_tabs);
  add_switch(_("Title and borders of the window"), options_.border);
  add_switch(_("New windows are maximised"), options_.maximised);
  add_number(_("Columns of new windows"), Options::kLeastColumns, Options::kMostColumns, 1, options_.columns);
  add_number(_("Rows of new windows"), Options::kLeastRows, Options::kMostRows, 1, options_.rows);
}

void Preferences::fill_colours() {
  // The buttons show the set that is used; the first change makes it the user's own.
  Options now = options_;
  make_own(now, N_Relief::theme() != RELIEF_LIGHT);
  std::vector<std::string> names;
  int current = 0;
  for (const ColourSet &set : colour_sets()) {
    if (options_.colours == set.name) current = static_cast<int>(names.size());
    names.emplace_back(_(set.title));
  }
  add_menu(_("Set of colours"), names, current, [this](int i) {
    options_.colours = colour_sets().at(static_cast<std::size_t>(i)).name;
    refill();
  });
  add_heading(_("Colours"));
  add_colours(_("Text"), {{now.text, &options_.text}});
  add_colours(_("Background"), {{now.own_ground, &options_.own_ground}});
  add_colours(_("Cursor"), {{now.cursor_colour, &options_.cursor_colour}});
  const auto part = [this, &now](std::size_t from) {
    std::vector<OwnColour> out;
    for (std::size_t i = from; i < from + options_.palette.size() / 2; ++i) out.push_back({now.palette[i], &options_.palette[i]});
    return out;
  };
  add_colours(_("The eight colours"), part(0));
  add_colours(_("The same, brighter"), part(options_.palette.size() / 2));
  add_heading(_("More"));
  add_optional(_("Own colour for the letter under the cursor"), options_.cursor_text, now.own_ground);
  add_optional(_("Own colour behind marked text"), options_.selection, now.palette[4]);
  add_optional(_("Own colour for marked text"), options_.selection_text, now.own_ground);
  add_optional(_("Own colour for bold text"), options_.bold_text, now.text);
  add_switch(_("Bold text is brighter"), options_.bright_bold);
}

void Preferences::fill_behaviour() {
  add_heading(_("Mouse"));
  add_menu(_("The right button"), {_("Opens a menu"), _("Pastes")}, options_.right_click);
  add_switch(_("The middle button closes tabs"), options_.middle_closes_tabs);
  add_switch(_("Underline links without holding Ctrl"), options_.links_on_hover);
  add_switch(_("Hide the pointer while typing"), options_.hide_pointer);
  const auto ends = [](const std::u32string &characters) {
    std::string out;
    for (const char32_t c : characters)
      if (c != U' ' && c != U'\t') vt::append_utf8(out, c);
    return out;
  };
  add_line(_("What ends a word"), _("For a double click; spaces always do"), ends(options_.habits.word_ends),
           [this](const std::string &text) { options_.habits.word_ends = U" \t" + vt::characters_of(text); });
  add_heading(_("Tabs"));
  add_switch(_("Open new tabs beside the current one"), options_.tab_beside);
  add_heading(_("Bell"));
  add_switch(_("Make a sound"), options_.bell_sounds);
  add_switch(_("Flash"), options_.bell_flashes);
}

void Preferences::fill_programs() {
  add_heading(_("Keys"));
  const std::vector<std::string> sent{_("DEL"), _("Control-H"), _("An escape sequence")};
  add_menu(_("Backspace sends"), sent, options_.backspace);
  add_menu(_("Delete sends"), sent, options_.delete_key);
  add_heading(_("Characters"));
  add_menu(_("Characters of unclear width"), {_("Narrow"), _("Wide")}, options_.habits.ambiguous_wide);
  add_switch(_("Join emoji made of several characters"), options_.habits.join_emoji);
  add_heading(_("What programs may do"));
  add_switch(_("Make text a link"), options_.habits.links);
  add_switch(_("Show pictures"), options_.habits.images);
  add_switch(_("Write to the clipboard"), options_.habits.clipboard);
  add_button(_("This page as it was at first"), [this] {
    const Options first;
    options_.backspace = first.backspace;
    options_.delete_key = first.delete_key;
    std::u32string word_ends = std::move(options_.habits.word_ends);  // on another page
    options_.habits = first.habits;
    options_.habits.word_ends = std::move(word_ends);
    changed_();
    refill();
  });
}

void Preferences::fill_shortcuts() {
  const char *section = "";
  for (const ActionInfo &info : actions()) {
    if (std::strcmp(section, info.section) != 0) add_heading(_(info.section));
    section = info.section;
    const auto action = static_cast<std::size_t>(info.action);
    add_shortcut(_(info.title), options_.shortcuts[action], nde::parse_shortcuts(info.keys),
                 [this, which = info.action](const std::vector<Shortcut> &keys) { give(options_.shortcuts, which, keys); });
  }
  add_button(_("All shortcuts as at first"), [this] {
    options_.shortcuts = first_shortcuts();
    changed_();
    refill();
  });
}

}  // namespace nexo
