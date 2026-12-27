// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "preferences.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Spinner.H>
#include <NTK/N_Switch.H>

#include <algorithm>
#include <vector>

#include "colours.hpp"
#include "font.hpp"
#include "i18n.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 460, kGap = 12, kEdge = 20, kKey = 36, kLabel = 170;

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

}  // namespace

Preferences::Preferences(Options &options, std::function<void()> changed)
    : N_Double_Window(kWidth, 2 * kEdge + 6 * kKey + 5 * kGap), options_(options), changed_(std::move(changed)) {
  copy_label(_("Terminal Preferences"));
  xclass("nexo-terminal");
  int y = kEdge;
  const auto name = [&](const char *text) {
    auto *box = new N_Box(kEdge, y, kLabel, kKey);
    box->copy_label(text);
    box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  };
  const int left = kEdge + kLabel + kGap, room = kWidth - kEdge - left;
  const auto choice = [&](const char *text, const std::vector<std::string> &names, int current,
                          std::function<void(int)> chosen) {
    name(text);
    auto *menu = new N_Choice(left, y, room, kKey);
    for (const std::string &line : names) menu->add(for_menu(line).c_str(), 0, nullptr);
    menu->value(current);
    menu->on([this, menu, chosen = std::move(chosen)] {
      chosen(menu->value());
      done();
    });
    y += kKey + kGap;
  };
  const auto number = [&](const char *text, int least, int most, int step, int &value) {
    name(text);
    auto *spinner = new N_Spinner(left, y, room, kKey);
    spinner->type(NTK_INT_INPUT);
    spinner->range(least, most);
    spinner->step(step);
    spinner->value(value);
    spinner->on([this, spinner, &value, least, most] {
      value = std::clamp(static_cast<int>(spinner->value()), least, most);
      done();
    });
    y += kKey + kGap;
  };

  std::vector<std::string> fonts = fixed_width_fonts();
  fonts.insert(fonts.begin(), "monospace");
  if (std::ranges::find(fonts, options.font) == fonts.end()) fonts.push_back(options.font);
  std::vector<std::string> shown = fonts;
  shown[0] = _("The system's");
  choice(_("Font"), shown, static_cast<int>(std::ranges::find(fonts, options.font) - fonts.begin()),
         [this, fonts](int i) { options_.font = fonts.at(static_cast<std::size_t>(i)); });
  number(_("Size of the letters"), Options::kSmallest, Options::kLargest, 1, options_.font_size);

  std::vector<std::string> colours;
  int current = 0;
  for (const ColourSet &set : colour_sets()) {
    if (options.colours == set.name) current = static_cast<int>(colours.size());
    colours.emplace_back(_(set.title));
  }
  choice(_("Colours"), colours, current,
         [this](int i) { options_.colours = colour_sets().at(static_cast<std::size_t>(i)).name; });
  choice(_("Cursor"), {_("Block"), _("Underline"), _("Bar")}, static_cast<int>(options.cursor),
         [this](int i) { options_.cursor = static_cast<vt::CursorForm>(i); });
  number(_("Lines to remember"), 0, Options::kMostHistory, 1000, options_.history);
  auto *blinks = new N_Switch(kEdge, y, kWidth - 2 * kEdge, kKey);
  blinks->copy_label(_("The cursor blinks"));
  blinks->value(options.cursor_blinks);
  blinks->on([this, blinks] {
    options_.cursor_blinks = blinks->value() != 0;
    done();
  });
  end();
}

void Preferences::done() { changed_(); }

}  // namespace nexo
