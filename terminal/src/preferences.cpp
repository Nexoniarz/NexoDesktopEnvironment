// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "preferences.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Color_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Spinner.H>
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
#include "picture_chooser.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 720, kHeight = 620, kGap = 10, kEdge = 20, kKey = 34, kLine = 22;
constexpr int kRoom = kWidth - 2 * kEdge - 16;  // beside the bar to scroll with
constexpr int kField = 300;                     // of the part to choose something in

// In a menu "/" would open another one, and "&" underline a letter.
std::string for_menu(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '/' || c == '\\' || c == '_') out += '\\';
    if (c == '&') out += '&';
    out += c;
  }
  return out;
}

std::string percent(int value) { return std::to_string(value) + " %"; }

// Shows a shortcut, and after a click waits for another. NTK's own one keeps
// the letter that Shift makes of a key, and not the key.
class KeyButton : public N_Button {
 public:
  KeyButton(int x, int y, int w, int h, std::string shown, std::function<void(Shortcut)> pressed)
      : N_Button(x, y, w, h), shown_(std::move(shown)), pressed_(std::move(pressed)) {
    copy_label(shown_.c_str());
    on([this] {
      waits_ = true;
      copy_label(_("Press the keys..."));
      take_focus();
    });
  }
  int handle(int event) override {
    if (waits_ && event == NTK_UNFOCUS) stop();
    if (!waits_ || (event != NTK_KEYDOWN && event != NTK_SHORTCUT)) return N_Button::handle(event);
    if (Ntk::event_key() == NTK_Escape) {
      stop();
      return 1;
    }
    const Shortcut keys{.key = Ntk::event_key(), .control = Ntk::event_ctrl() != 0, .shift = Ntk::event_shift() != 0,
                        .alt = Ntk::event_alt() != 0};
    if (!fits(keys)) return 1;  // a key like Ctrl alone, or one to write with
    waits_ = false;
    pressed_(keys);
    return 1;
  }

 private:
  void stop() {
    waits_ = false;
    copy_label(shown_.c_str());
  }

  std::string shown_;
  std::function<void(Shortcut)> pressed_;
  bool waits_ = false;
};

}  // namespace

Preferences::Preferences(Options &options, std::function<void()> changed)
    : N_Double_Window(kWidth, kHeight), options_(options), changed_(std::move(changed)) {
  copy_label(_("Terminal Preferences"));
  xclass("nexo-terminal");
  color(N_Relief::color(RELIEF_GROUND));
  pages_ = new N_Segmented(kEdge, kEdge, kWidth - 2 * kEdge, kKey);
  for (const char *name : {_("General"), _("Look"), _("Colours"), _("Behaviour"), _("Programs"), _("Shortcuts")})
    pages_->add(name);
  pages_->value(0);
  pages_->on([this] { fill(); });
  end();
  size_range(kWidth, kHeight / 2);
  fill();
}

void Preferences::fill() {
  if (page_) {
    remove(page_);
    Ntk::delete_widget(page_);  // one of its widgets may have called us
  }
  const int top = pages_->y() + kKey + kGap;
  page_ = new N_Scroll(0, top, w(), h() - top);
  page_->type(N_Scroll::VERTICAL);
  page_->box(NTK_NO_BOX);
  y_ = top + kGap;
  using Fill = void (Preferences::*)();
  constexpr std::array<Fill, 6> kPages{&Preferences::fill_general,   &Preferences::fill_look,
                                       &Preferences::fill_colours,   &Preferences::fill_behaviour,
                                       &Preferences::fill_programs,  &Preferences::fill_shortcuts};
  (this->*kPages.at(static_cast<std::size_t>(std::max(pages_->value(), 0))))();
  new N_Box(kEdge, y_, 1, kEdge);  // room below the last row
  page_->end();
  add(page_);
  resizable(page_);
  redraw();
}

void Preferences::refill() {
  const int at = page_->yposition();
  fill();
  page_->scroll_to(0, at);
}

// --- rows

void Preferences::add_heading(const char *text) {
  if (y_ > page_->y() + kGap) y_ += kGap;
  auto *box = new N_Box(kEdge, y_, kRoom, kLine);
  box->copy_label(text);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  box->labelfont(NTK_HELVETICA_BOLD);
  y_ += kLine + kGap;
}

void Preferences::add_name(const char *text, int width) {
  auto *box = new N_Box(kEdge, y_, width, kKey);
  box->copy_label(text);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
}

void Preferences::add_switch(const char *text, bool &value) {
  auto *key = new N_Switch(kEdge, y_, kRoom, kKey);
  key->copy_label(text);
  key->value(value);
  key->on([this, key, &value] {
    value = key->value() != 0;
    changed_();
  });
  y_ += kKey + kGap;
}

void Preferences::add_menu(const char *text, const std::vector<std::string> &names, int current,
                           std::function<void(int)> chosen) {
  add_name(text, kRoom - kField - kGap);
  auto *menu = new N_Choice(kEdge + kRoom - kField, y_, kField, kKey);
  for (const std::string &line : names) menu->add(for_menu(line).c_str(), 0, nullptr);
  menu->value(current);
  menu->copy_tooltip(text);
  menu->on([this, menu, chosen = std::move(chosen)] {
    chosen(menu->value());
    changed_();
  });
  y_ += kKey + kGap;
}

void Preferences::add_number(const char *text, int least, int most, int step, int &value) {
  add_name(text, kRoom - kField - kGap);
  auto *spinner = new N_Spinner(kEdge + kRoom - kField, y_, kField, kKey);
  spinner->type(NTK_INT_INPUT);
  spinner->range(least, most);
  spinner->step(step);
  spinner->value(value);
  spinner->on([this, spinner, &value, least, most] {
    value = std::clamp(static_cast<int>(spinner->value()), least, most);
    changed_();
  });
  y_ += kKey + kGap;
}

void Preferences::add_percent(const char *text, int least, int most, int &value) {
  constexpr int kNumber = 60, kStep = 5;
  add_name(text, kRoom - kField - kGap);
  auto *number = new N_Box(kEdge + kRoom - kNumber, y_, kNumber, kKey);
  number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
  number->copy_label(percent(value).c_str());
  auto *slider = new N_Slider(kEdge + kRoom - kField, y_, kField - kNumber, kKey);
  slider->type(NTK_HOR_FILL_SLIDER);
  slider->bounds(least, most);
  slider->step(kStep);
  slider->value(value);
  slider->copy_tooltip(text);
  slider->on([this, slider, number, &value] {
    const int now = static_cast<int>(slider->value());
    if (now == value) return;
    value = now;
    number->copy_label(percent(now).c_str());
    page_->redraw();
    changed_();
  });
  y_ += kKey + kGap;
}

void Preferences::add_line(const char *text, const char *tip, const std::string &value,
                           std::function<void(std::string)> changed) {
  add_name(text, kRoom - kField - kGap);
  auto *line = new N_Input(kEdge + kRoom - kField, y_, kField, kKey);
  line->value(value.c_str());
  line->copy_tooltip(tip);
  line->when(NTK_WHEN_CHANGED);
  line->on([this, line, changed = std::move(changed)] {
    changed(line->value());
    changed_();
  });
  y_ += kKey + kGap;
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

void Preferences::add_shortcut(Action action, const char *title) {
  constexpr int kSmall = 76;
  const int width = kField - 2 * (kSmall + kGap) + 60, x = kEdge + kRoom - width - 2 * (kSmall + kGap);
  std::vector<Shortcut> &keys = options_.shortcuts[static_cast<std::size_t>(action)];
  add_name(title, x - kEdge - kGap);
  std::string shown;
  for (const Shortcut &one : keys) shown += (shown.empty() ? "" : ", ") + text_of(one);
  auto *key = new KeyButton(x, y_, width, kKey, shown.empty() ? _("None") : shown, [this, action](Shortcut pressed) {
    give(options_.shortcuts, action, pressed);
    changed_();
    refill();
  });
  key->align(NTK_ALIGN_CENTER | NTK_ALIGN_CLIP | NTK_ALIGN_INSIDE);
  key->copy_tooltip(shown.c_str());
  auto *clear = new N_Button(x + width + kGap, y_, kSmall, kKey);
  clear->copy_label(_("Clear"));
  if (keys.empty()) clear->deactivate();
  clear->on([this, &keys] {
    keys.clear();
    changed_();
    refill();
  });
  auto *reset = new N_Button(x + width + kSmall + 2 * kGap, y_, kSmall, kKey);
  reset->copy_label(_("Reset"));
  std::vector<Shortcut> first = first_shortcuts()[static_cast<std::size_t>(action)];
  if (keys == first) reset->deactivate();
  reset->on([this, &keys, first = std::move(first)] {
    for (std::vector<Shortcut> &others : options_.shortcuts)
      std::erase_if(others, [&first](const Shortcut &one) { return std::ranges::find(first, one) != first.end(); });
    keys = first;
    changed_();
    refill();
  });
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
             if (options_.ground == Ground::Picture && options_.picture.empty()) options_.picture = nde::choose_picture({});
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
    choose->on([this] {
      std::string chosen = nde::choose_picture(options_.picture);
      if (chosen.empty()) return;
      options_.picture = std::move(chosen);
      changed_();
      refill();
    });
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
  auto *reset = new N_Button(kEdge, y_ + kGap, kField, kKey);
  reset->copy_label(_("This page as it was at first"));
  reset->on([this] {
    const Options first;
    options_.backspace = first.backspace;
    options_.delete_key = first.delete_key;
    std::u32string word_ends = std::move(options_.habits.word_ends);  // on another page
    options_.habits = first.habits;
    options_.habits.word_ends = std::move(word_ends);
    changed_();
    refill();
  });
  y_ += kKey + 2 * kGap;
}

void Preferences::fill_shortcuts() {
  const char *section = "";
  for (const ActionInfo &info : actions()) {
    if (std::strcmp(section, info.section) != 0) add_heading(_(info.section));
    section = info.section;
    add_shortcut(info.action, _(info.title));
  }
  auto *reset = new N_Button(kEdge, y_ + kGap, kField, kKey);
  reset->copy_label(_("All shortcuts as at first"));
  reset->on([this] {
    options_.shortcuts = first_shortcuts();
    changed_();
    refill();
  });
  y_ += kKey + 2 * kGap;
}

}  // namespace nexo
