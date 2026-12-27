// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "screen.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"
#include "style_picker.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kCellWidth = 104, kCellHeight = 104, kEdge = 12;
constexpr int kIcon = 48, kIconTop = 8, kTextTop = 62, kLine = 17;

// The start of the text that fits into a line, at a space if there is one.
std::string first_line(std::string &rest, int width) {
  if (n_width(rest.c_str()) <= width) return std::exchange(rest, {});
  std::size_t end = 0, space = 0;
  for (std::size_t i = 1; i <= rest.size(); ++i) {
    // Only between letters of UTF-8.
    if (i < rest.size() && (static_cast<unsigned char>(rest[i]) & 0xC0) == 0x80) continue;
    if (n_width(rest.substr(0, i).c_str()) > width) break;
    end = i;
    if (i < rest.size() && rest[i] == ' ') space = i;
  }
  if (space > 0) end = space;
  if (end == 0) return std::exchange(rest, {});
  std::string line = rest.substr(0, end);
  rest.erase(0, end + (space > 0 ? 1 : 0));
  return line;
}

int rows_in(int height) { return std::max((height - 2 * kEdge) / kCellHeight, 1); }

}  // namespace

Screen::Screen(int number, SettingsClient &settings, Host host)
    : N_Shell_Window(100, 100), settings_(settings), host_(std::move(host)) {
  copy_label(_("Desktop"));
  layer(BACKGROUND);
  edges(EDGE_ALL);
  reserve(-1);
  keyboard(KEYBOARD_NEVER);
  screen(number);
  spot_ = new N_Box(0, 0, 1, 1);
  end();
}

Screen::~Screen() = default;

bool Screen::busy() const { return in_menu_ || (picker_ && picker_->shown()); }

void Screen::set_style(const WallpaperStyle &style) {
  style_ = style;
  make_current();
  wallpaper_.prepare(style_, w(), h());
  redraw();
}

void Screen::set_entries(std::vector<Entry> entries) {
  const std::filesystem::path selected =
      selected_ >= 0 ? entries_[static_cast<std::size_t>(selected_)].path : std::filesystem::path();
  entries_ = std::move(entries);
  const auto it = std::ranges::find(entries_, selected, &Entry::path);
  selected_ = it == entries_.end() ? -1 : static_cast<int>(it - entries_.begin());
  redraw();
}

std::vector<Screen::Cell> Screen::cells() const {
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_work_area(x, y, width, height, screen());  // not below the taskbar
  x -= this->x();
  y -= this->y();
  const int rows = rows_in(height);
  const int columns = std::max((width - 2 * kEdge) / kCellWidth, 1);
  std::vector<Cell> out;
  const int count = std::min(static_cast<int>(entries_.size()), rows * columns);
  for (int i = 0; i < count; ++i)
    out.push_back({x + kEdge + i / rows * kCellWidth, y + kEdge + i % rows * kCellHeight});
  return out;
}

int Screen::entry_at(int x, int y) const {
  const std::vector<Cell> places = cells();
  for (std::size_t i = 0; i < places.size(); ++i)
    if (x >= places[i].x && x < places[i].x + kCellWidth && y >= places[i].y &&
        y < places[i].y + kCellHeight)
      return static_cast<int>(i);
  return -1;
}

void Screen::draw() {
  wallpaper_.draw(w(), h());
  const std::vector<Cell> places = cells();
  for (std::size_t i = 0; i < places.size(); ++i)
    if (n_not_clipped(places[i].x, places[i].y, kCellWidth, kCellHeight))
      draw_entry(entries_[i], places[i], static_cast<int>(i) == selected_);
}

void Screen::draw_entry(const Entry &entry, Cell cell, bool selected) const {
  if (selected) {
    n_color(N_Relief::color(RELIEF_KEY));
    n_rounded_rectf(cell.x + 2, cell.y + 2, kCellWidth - 4, kCellHeight - 4, 8);
  }
  N_Image *icon = nullptr;
  for (const std::string &name : entry.icons)
    if ((icon = find_icon(name, kIcon))) break;
  if (icon) icon->draw(cell.x + (kCellWidth - icon->w()) / 2, cell.y + kIconTop);

  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  std::string rest = printable(entry.name);
  constexpr int kWidth = kCellWidth - 8;
  std::array<std::string, 2> lines;
  lines[0] = first_line(rest, kWidth);
  lines[1] = shortened(rest, kWidth);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].empty()) continue;
    const auto put = [&](int dx, int dy) {
      n_draw(lines[i].c_str(), cell.x + 4 + dx, cell.y + kTextTop + static_cast<int>(i) * kLine + dy,
             kWidth, kLine, NTK_ALIGN_CENTER | NTK_ALIGN_CLIP, nullptr, 0);
    };
    if (wallpaper_.has_picture() && !selected) {
      // A picture may have any colour there: white with a dark edge is always read.
      n_color(NTK_BLACK);
      for (const auto &[dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}}) put(dx, dy);
      n_color(NTK_WHITE);
    } else {
      n_color(N_Relief::color(RELIEF_TEXT));
    }
    put(0, 0);
  }
}

void Screen::select(int index) {
  if (index == selected_) return;
  selected_ = index;
  redraw();
}

int Screen::rows() const {
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_work_area(x, y, width, height, screen());
  return rows_in(height);
}

bool Screen::press_key(int key) {
  const int count = static_cast<int>(cells().size());
  if (count == 0) return false;
  int to = selected_;
  switch (key) {
    case NTK_Up: --to; break;
    case NTK_Down: ++to; break;
    case NTK_Left: to -= rows(); break;
    case NTK_Right: to += rows(); break;
    case NTK_Home: to = 0; break;
    case NTK_End: to = count - 1; break;
    case NTK_Escape: select(-1); return true;
    case NTK_Enter:
    case NTK_KP_Enter:
      if (selected_ >= 0) host_.open(Entry(entries_[static_cast<std::size_t>(selected_)]));
      return true;
    default: return false;
  }
  if (selected_ < 0) to = 0;  // the first key only shows where one is
  if (to >= 0 && to < count) select(to);
  return true;
}

int Screen::handle(int event) {
  if (event == NTK_KEYBOARD && press_key(Ntk::event_key())) return 1;
  if (event == NTK_FOCUS || event == NTK_UNFOCUS) return 1;
  if (event != NTK_PUSH) return N_Shell_Window::handle(event);
  const int index = entry_at(Ntk::event_x(), Ntk::event_y());
  const bool again = index >= 0 && index == selected_;
  select(index);
  // Copies: the list may be read anew while a menu is open.
  if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
    if (index >= 0) show_entry_menu(Entry(entries_[static_cast<std::size_t>(index)]));
    else show_menu();
  } else if (Ntk::event_button() == NTK_LEFT_MOUSE && again && Ntk::event_clicks() > 0) {
    Ntk::event_clicks(0);  // a third click isn't a second double click
    host_.open(Entry(entries_[static_cast<std::size_t>(index)]));
  }
  return 1;
}

void Screen::show_entry_menu(const Entry &entry) {
  Menu menu;
  menu.add(_("Open"), [&] { host_.open(entry); });
  in_menu_ = true;
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
  in_menu_ = false;
}

void Screen::show_menu() {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  spot_->position(x, y);
  Menu menu;
  const auto symbol = [](const char *name) { return N_Icon::get(name, kMenuIcon); };
  if (host_.open_folder)
    menu.add(_("Open the desktop folder"), host_.open_folder, symbol("folder"));
  if (settings_.available()) {
    menu.add_check(_("Show icons"), settings_.on(kDesktopIcons),
                   [this] { settings_.set(kDesktopIcons, !settings_.on(kDesktopIcons)); });
    menu.divider();
    menu.add(_("Picture as the background…"), host_.choose_picture, symbol("image-x-generic"));
    if (!style_.picture.empty()) {
      menu.begin(_("Fit of the picture"), nullptr);
      const std::array<std::pair<const char *, const char *>, 5> fits{{{"fill", _("Fill the screen")},
                                                                       {"fit", _("Show all of it")},
                                                                       {"center", _("In the middle")},
                                                                       {"stretch", _("Stretch")},
                                                                       {"tile", _("Tiles")}}};
      for (const auto &[fit, name] : fits)
        menu.add_check(name, style_.fit == fit,
                       [this, fit = fit] { settings_.set(kWallpaperFit, std::string(fit)); });
      menu.end();
    }
    menu.add(_("Pattern and colour…"), [this] { pick_style(); },
             symbol("preferences-desktop-wallpaper"));
  }
  if (host_.open_settings) {
    menu.divider();
    menu.add(_("All settings"), host_.open_settings, symbol("preferences-system"));
  }
  in_menu_ = true;
  menu.show_at(x, y, 0, 0);
  in_menu_ = false;
}

void Screen::pick_style() {
  if (!picker_) {
    N_Group::current(nullptr);
    picker_ = std::make_unique<StylePicker>(style_.pattern, style_.hue, [this] {
      settings_.set(kWallpaperPattern, std::string(name_of(style_.pattern)));
      settings_.set(kWallpaperColour, std::string(info(style_.hue).name));
      settings_.set(kWallpaper, std::string());
    });
  }
  picker_->popup(spot_);
}

}  // namespace nde
