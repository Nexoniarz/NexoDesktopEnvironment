// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "screen.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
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

constexpr int kLock = 16, kBadge = 22;

std::unique_ptr<N_RGB_Image> pale_picture(const std::string &name, int size) {
  constexpr int kSharp = 2;  // for screens with more pixels
  constexpr unsigned kPart = 45, kWhole = 100;
  auto picture = icon_picture(name, kSharp * size);
  if (!picture || picture->d() != 4) return nullptr;
  const auto width = static_cast<std::size_t>(picture->data_w()), height = static_cast<std::size_t>(picture->data_h());
  const std::size_t row = picture->ld() ? static_cast<std::size_t>(picture->ld()) : width * 4;
  auto pixels = std::make_unique<uchar[]>(width * height * 4);
  for (std::size_t y = 0; y < height; ++y)
    for (std::size_t i = 0; i < width * 4; ++i) {
      const uchar value = picture->array[y * row + i];
      pixels[y * width * 4 + i] = i % 4 == 3 ? static_cast<uchar>(value * kPart / kWhole) : value;
    }
  auto pale = std::make_unique<N_RGB_Image>(pixels.release(), picture->data_w(), picture->data_h(), 4);
  pale->alloc_array = 1;  // it frees them
  pale->scale(size, size, 1, 1);
  return pale;
}

// In the corner of a disk's picture.
void draw_lock(bool open, int x, int y) {
  N_Image *lock = open ? first_icon({"changes-allow-symbolic", "system-lock-screen-symbolic"}, kLock)
                       : first_icon({"changes-prevent-symbolic", "system-lock-screen-symbolic"}, kLock);
  if (!lock) return;
  n_color(N_Relief::color(RELIEF_KEY));
  n_rounded_rectf(x, y, kBadge, kBadge, kBadge / 2);
  lock->draw(x + (kBadge - kLock) / 2, y + (kBadge - kLock) / 2);
}

}  // namespace

Screen::Screen(int number, SettingsClient &settings, Places &places, Host host)
    : N_Shell_Window(100, 100), settings_(settings), places_(places), host_(std::move(host)) {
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
  soft_text_.forget();
  pale_.clear();
  redraw();
}

void Screen::set_entries(std::vector<Entry> entries) {
  const std::string selected = selected_ >= 0 ? entries_[static_cast<std::size_t>(selected_)].key : std::string();
  std::set<std::string> chosen, before;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (is_chosen(i)) chosen.insert(entries_[i].key);
    if (i < before_.size() && before_[i]) before.insert(entries_[i].key);
  }
  entries_ = std::move(entries);
  const auto it = std::ranges::find(entries_, selected, &Entry::key);
  selected_ = it == entries_.end() ? -1 : static_cast<int>(it - entries_.begin());
  chosen_.assign(entries_.size(), false);
  before_.assign(entries_.size(), false);
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    chosen_[i] = chosen.contains(entries_[i].key);
    before_[i] = before.contains(entries_[i].key);
  }
  if (selected_ < 0) dragging_ = false;
  if (name_ && std::ranges::find(entries_, named_, &Entry::path) == entries_.end()) end_naming(false);
  soft_text_.forget();
  arrange();
}

Screen::Cell Screen::Grid::cell(Slot slot) const {
  return {x + slot.column * step_x, y + slot.row * step_y};
}

Screen::Grid Screen::grid() const {
  int left = 0, top = 0, width = 0, height = 0;
  Ntk::screen_work_area(left, top, width, height, screen());  // not below the taskbar
  width -= 2 * kEdge;
  height -= 2 * kEdge;
  const int columns = std::max(width / kCellWidth, 1), rows = std::max(height / kCellHeight, 1);
  return {left - x() + kEdge, top - y() + kEdge, columns, rows, std::max(width / columns, kCellWidth), std::max(height / rows, kCellHeight)};
}

namespace {
std::vector<std::string> names_of(const std::vector<Entry> &entries) {
  std::vector<std::string> out;
  for (const Entry &entry : entries) out.push_back(entry.key);
  return out;
}
}  // namespace

void Screen::arrange() {
  arranged_ = grid();
  slots_ = places_.arrange(names_of(entries_), arranged_.columns, arranged_.rows);
  redraw();
}

int Screen::entry_at(int x, int y) const {
  for (std::size_t i = 0; i < slots_.size(); ++i) {
    if (!slots_[i]) continue;
    const Cell cell = arranged_.cell(*slots_[i]);
    if (x >= cell.x && x < cell.x + kCellWidth && y >= cell.y && y < cell.y + kCellHeight)
      return static_cast<int>(i);
  }
  return -1;
}

void Screen::draw() {
  if (name_ && (damage() & ~NTK_DAMAGE_CHILD) == 0) return update_child(*name_);
  wallpaper_.draw(0, 0, w(), h());
  for (std::size_t i = 0; i < slots_.size(); ++i) {
    const bool selected = is_chosen(i);
    if (!slots_[i] || (selected && dragging_)) continue;
    const Cell cell = arranged_.cell(*slots_[i]);
    if (n_not_clipped(cell.x, cell.y, kCellWidth, kCellHeight)) draw_entry(entries_[i], cell, selected);
  }
  if (dragging_) {  // last, as they are above the others
    const Cell from = arranged_.cell(*slots_[static_cast<std::size_t>(selected_)]);
    const int right = Ntk::event_x() - grabbed_.x - from.x, down = Ntk::event_y() - grabbed_.y - from.y;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
      if (!slots_[i] || !is_chosen(i)) continue;
      const Cell cell = arranged_.cell(*slots_[i]);
      draw_entry(entries_[i], {cell.x + right, cell.y + down}, true);
    }
  }
  if (sweeping_) {
    constexpr double kThrough = 0.2;  // what is below stays easy to see
    const auto [x, y, w, h] = frame();
    n_color(N_Relief::color(RELIEF_ACCENT));
    n_alpha(kThrough);
    n_rectf(x, y, w, h);
    n_alpha(1);
    n_rect(x, y, w, h);
  }
  if (name_) draw_child(*name_);
}

void Screen::select_file(const std::filesystem::path &file) {
  const auto it = std::ranges::find(entries_, file, &Entry::path);
  select(it == entries_.end() ? -1 : static_cast<int>(it - entries_.begin()));
}

void Screen::ask_name(const std::filesystem::path &file) {
  end_naming(false);
  const auto it = std::ranges::find(entries_, file, &Entry::path);
  if (it == entries_.end() || !it->is_file()) return;
  const auto index = it - entries_.begin();
  const auto &slot = slots_[static_cast<std::size_t>(index)];
  if (!slot) return;
  select(static_cast<int>(index));
  const Cell cell = arranged_.cell(*slot);
  constexpr int kHeight = 28, kWidth = 2 * kCellWidth;
  named_ = file;
  begin();
  // Wider than the cell, for names are, but still on the screen.
  name_ = new N_Input(std::clamp(cell.x + (kCellWidth - kWidth) / 2, 0, std::max(w() - kWidth, 0)),
                      cell.y + kTextTop - 4, kWidth, kHeight);
  end();
  const std::string name = printable(file.filename().string());
  name_->value(name.c_str());
  // The part before the ending is what one wants to change.
  const auto length = static_cast<int>(name.size());
  const auto stem = static_cast<int>(std::filesystem::path(name).stem().string().size());
  name_->insert_position(it->folder ? length : stem, 0);
  name_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  name_->on([this] { end_naming(true); });
  name_->take_focus();
  redraw();
}

void Screen::end_naming(bool take) {
  if (!name_) return;
  const std::string name = name_->value();
  N_Input *old = std::exchange(name_, nullptr);
  old->hide();
  Ntk::focus(this);
  Ntk::delete_widget(old);  // later, as this may be its own callback
  redraw();
  const std::filesystem::path file = std::exchange(named_, {});
  if (!take || name.empty() || name == printable(file.filename().string())) return;
  if (const auto it = std::ranges::find(entries_, file, &Entry::path); it != entries_.end())
    host_.rename(Entry(*it), name);
}

// That of a disk that isn't mounted is pale.
N_Image *Screen::picture_of(const Entry &entry) {
  const auto it = std::ranges::find_if(entry.icons, [](const std::string &name) { return find_icon(name, kIcon) != nullptr; });
  if (it == entry.icons.end()) return nullptr;
  if (!entry.is_away()) return find_icon(*it, kIcon);
  auto &pale = pale_[*it];
  if (!pale) pale = pale_picture(*it, kIcon);
  return pale.get();
}

void Screen::draw_entry(const Entry &entry, Cell cell, bool selected) {
  if (selected) {
    n_color(N_Relief::color(RELIEF_KEY));
    n_rounded_rectf(cell.x + 2, cell.y + 2, kCellWidth - 4, kCellHeight - 4,
                    N_Relief::radius(RELIEF_RADIUS_KEY));
  }
  if (N_Image *icon = picture_of(entry)) icon->draw(cell.x + (kCellWidth - icon->w()) / 2, cell.y + kIconTop);
  if (entry.lock != Entry::Lock::Absent) {  // it stands out a little at the corner
    const int right = cell.x + (kCellWidth + kIcon) / 2, bottom = cell.y + kIconTop + kIcon;
    draw_lock(entry.lock == Entry::Lock::Open, right - kBadge + 4, bottom - kBadge + 2);
  }

  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  std::string rest = printable(entry.name);
  constexpr int kWidth = kCellWidth - 8;
  std::array<std::string, 2> lines;
  lines[0] = first_line(rest, kWidth);
  lines[1] = shortened(rest, kWidth);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].empty()) continue;
    const int x = cell.x + 4, y = cell.y + kTextTop + static_cast<int>(i) * kLine;
    if (wallpaper_.has_picture() && !selected) {
      soft_text_.draw(lines[i], x, y, kWidth, kLine);
    } else {
      n_color(N_Relief::color(RELIEF_TEXT));
      n_draw(lines[i].c_str(), x, y, kWidth, kLine, NTK_ALIGN_CENTER | NTK_ALIGN_CLIP, nullptr, 0);
    }
  }
}

void Screen::select(int index) {
  selected_ = index;
  chosen_.assign(entries_.size(), false);
  if (index >= 0) chosen_[static_cast<std::size_t>(index)] = true;
  redraw();
}

void Screen::toggle(int index) {
  const auto at = static_cast<std::size_t>(index);
  chosen_.resize(entries_.size());
  chosen_[at] = !chosen_[at];
  const auto first = std::ranges::find(chosen_, true);
  selected_ = chosen_[at] ? index : first == chosen_.end() ? -1 : static_cast<int>(first - chosen_.begin());
  redraw();
}

void Screen::select_all() {
  chosen_.assign(entries_.size(), true);
  if (selected_ < 0) selected_ = 0;
  redraw();
}

std::vector<Entry> Screen::chosen_files() const {
  std::vector<Entry> out;
  for (std::size_t i = 0; i < entries_.size(); ++i)
    if (is_chosen(i) && entries_[i].is_file()) out.push_back(entries_[i]);
  return out;
}

std::array<int, 4> Screen::frame() const {
  const int x = std::clamp(Ntk::event_x(), 0, w() - 1), y = std::clamp(Ntk::event_y(), 0, h() - 1);
  return {std::min(x, swept_from_.x), std::min(y, swept_from_.y), std::abs(x - swept_from_.x) + 1, std::abs(y - swept_from_.y) + 1};
}

void Screen::sweep() {
  const auto [x, y, w, h] = frame();
  chosen_ = before_;
  chosen_.resize(entries_.size());
  int first = -1;
  for (std::size_t i = 0; i < slots_.size(); ++i) {
    if (!slots_[i]) continue;
    // The picture and the name, and not the empty corners of the cell.
    constexpr int kAside = (kCellWidth - kIcon) / 2 - 8;
    const Cell cell = arranged_.cell(*slots_[i]);
    const int left = cell.x + kAside, top = cell.y + kIconTop, right = cell.x + kCellWidth - kAside, bottom = cell.y + kTextTop + kLine;
    if (x < right && x + w > left && y < bottom && y + h > top) chosen_[i] = true;
    if (chosen_[i] && first < 0) first = static_cast<int>(i);
  }
  if (selected_ < 0 || !is_chosen(static_cast<std::size_t>(selected_))) selected_ = first;
  redraw();
}

// The nearest one in the direction of the key; the selected one if there is none.
int Screen::next_entry(int key) const {
  const auto find = [this](auto better) {
    int best = -1;
    for (std::size_t i = 0; i < slots_.size(); ++i)
      if (slots_[i] && (best < 0 || better(*slots_[i], *slots_[static_cast<std::size_t>(best)])))
        best = static_cast<int>(i);
    return best;
  };
  if (key == NTK_End) return find(std::greater<Slot>());
  if (key == NTK_Home || selected_ < 0) return find(std::less<Slot>());
  const auto &from = slots_[static_cast<std::size_t>(selected_)];
  if (!from) return selected_;
  int best = selected_, least = 0;
  for (std::size_t i = 0; i < slots_.size(); ++i) {
    if (!slots_[i]) continue;
    const int right = slots_[i]->column - from->column, down = slots_[i]->row - from->row;
    const int ahead = key == NTK_Left ? -right : key == NTK_Right ? right : key == NTK_Up ? -down : down;
    const int aside = std::abs(key == NTK_Left || key == NTK_Right ? down : right);
    if (ahead <= 0) continue;
    constexpr int kAside = 3;  // rather far ahead than on another line
    const int distance = ahead + kAside * aside;
    if (best == selected_ || distance < least) {
      best = static_cast<int>(i);
      least = distance;
    }
  }
  return best;
}

bool Screen::press_key(int key) {
  if (name_) {
    if (key == NTK_Escape) end_naming(false);
    return true;  // the others are the field's
  }
  if (entries_.empty()) return false;
  // Ctrl alone, as Ctrl+Alt and the like are others' keys.
  if (key == 'a' && (Ntk::event_state() & (NTK_CTRL | NTK_ALT | NTK_META)) == NTK_CTRL) {
    select_all();
    return true;
  }
  // Copies: the list may be read anew while a question is open. Places have no name or trash.
  const bool is_file = selected_ >= 0 && entries_[static_cast<std::size_t>(selected_)].is_file();
  const auto with_selected = [this](const std::function<void(const Entry &)> &work) {
    if (selected_ >= 0) work(Entry(entries_[static_cast<std::size_t>(selected_)]));
  };
  switch (key) {
    case NTK_Up: case NTK_Down: case NTK_Left: case NTK_Right: case NTK_Home: case NTK_End:
      select(next_entry(key));
      return true;
    case NTK_Escape: select(-1); return true;
    case NTK_Enter: case NTK_KP_Enter: {
      std::vector<Entry> chosen;
      for (std::size_t i = 0; i < entries_.size(); ++i)
        if (is_chosen(i)) chosen.push_back(entries_[i]);
      for (const Entry &entry : chosen) host_.open(entry);
      return true;
    }
    case NTK_Delete:
      if (const auto files = chosen_files(); !files.empty()) host_.trash(files);
      return true;
    case NTK_F + 2:
      if (is_file) with_selected([this](const Entry &entry) { ask_name(entry.path); });
      return true;
    default: return false;
  }
}

// Moves the chosen entries with the pointer; a click that shakes a little stays a click.
bool Screen::drag() {
  if (!Ntk::event_button1()) return false;
  if (sweeping_) {
    sweep();
    return true;
  }
  if (selected_ < 0 || !slots_[static_cast<std::size_t>(selected_)]) return false;
  if (!dragging_ && Ntk::event_is_click()) return true;
  dragging_ = true;
  redraw();
  return true;
}

void Screen::drop() {
  if (std::exchange(sweeping_, false)) redraw();
  const bool only_one = std::exchange(only_one_, false);
  if (!std::exchange(dragging_, false) || selected_ < 0) {
    if (only_one) select(selected_);
    return;
  }
  const auto dropped = static_cast<std::size_t>(selected_);
  // The cell under the middle of what is dragged.
  const int x = Ntk::event_x() - grabbed_.x + arranged_.step_x / 2 - arranged_.x;
  const int y = Ntk::event_y() - grabbed_.y + arranged_.step_y / 2 - arranged_.y;
  const Slot to{std::clamp(x / arranged_.step_x, 0, arranged_.columns - 1),
                std::clamp(y / arranged_.step_y, 0, arranged_.rows - 1)};
  move_slots(slots_, chosen_, dropped, to, arranged_.columns, arranged_.rows);
  if (!places_.keep(names_of(entries_), slots_))
    std::fputs("nexo-desktop: cannot save the places of the files\n", stderr);
  redraw();
}

int Screen::handle(int event) {
  if (name_ && Ntk::event_inside(name_) && (event == NTK_PUSH || event == NTK_DRAG))
    return N_Shell_Window::handle(event);
  if (event == NTK_KEYBOARD && press_key(Ntk::event_key())) return 1;
  // The keyboard comes back to the window when a menu closes; it is for the name then.
  if (event == NTK_FOCUS && name_) return name_->take_focus();
  if (event == NTK_FOCUS || event == NTK_UNFOCUS) return 1;
  if (event == NTK_DRAG && drag()) return 1;
  if (event == NTK_RELEASE) {
    drop();
    return 1;
  }
  if (event != NTK_PUSH) return N_Shell_Window::handle(event);
  end_naming(true);
  press(entry_at(Ntk::event_x(), Ntk::event_y()));
  return 1;
}

void Screen::press(int index) {
  const bool control = Ntk::event_ctrl() != 0, left = Ntk::event_button() == NTK_LEFT_MOUSE;
  const auto at = static_cast<std::size_t>(index);
  only_one_ = false;
  if (index < 0) {
    if (!control) select(-1);
    if (left) {
      sweeping_ = true;
      swept_from_ = {Ntk::event_x(), Ntk::event_y()};
      before_ = chosen_;
    } else if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
      show_menu();
    }
    return;
  }
  const bool again = index == selected_, several = std::ranges::count(chosen_, true) > 1;
  if (control && left) return toggle(index);
  if (several && is_chosen(at)) {
    selected_ = index;  // all of them stay, as they may be dragged or have a menu
    only_one_ = left;
  } else {
    select(index);
  }
  if (slots_[at]) {
    const Cell cell = arranged_.cell(*slots_[at]);
    grabbed_ = {Ntk::event_x() - cell.x, Ntk::event_y() - cell.y};
  }
  // Copies: the list may be read anew while a menu is open.
  if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
    if (const auto files = chosen_files(); files.size() > 1) show_files_menu(files);
    else show_entry_menu(Entry(entries_[at]));
  } else if (left && again && Ntk::event_clicks() > 0) {
    Ntk::event_clicks(0);  // a third click isn't a second double click
    host_.open(Entry(entries_[at]));
  }
}

void Screen::show_files_menu(const std::vector<Entry> &files) {
  Menu menu;
  menu.add(_("Open"), "document-open-symbolic", [&] {
    for (const Entry &entry : files) host_.open(entry);
  });
  host_.add_programs(menu, files);
  menu.divider();
  menu.add(_("Move to the trash"), "user-trash-symbolic", [&] { host_.trash(files); });
  if (host_.show_properties) menu.add(_("Properties"), "document-properties-symbolic", [&] { host_.show_properties(files); });
  in_menu_ = true;
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
  in_menu_ = false;
}

void Screen::show_entry_menu(const Entry &entry) {
  Menu menu;
  menu.add(entry.lock == Entry::Lock::Closed ? _("Unlock and open…") : _("Open"), "document-open-symbolic", [&] { host_.open(entry); });
  if (entry.is_file()) {
    host_.add_programs(menu, {entry});
    menu.divider();
    menu.add(_("Rename…"), "document-edit-symbolic", [&] { ask_name(entry.path); });
    menu.add(_("Move to the trash"), "user-trash-symbolic", [&] { host_.trash({entry}); });
    if (host_.show_properties) menu.add(_("Properties"), "document-properties-symbolic", [&] { host_.show_properties({entry}); });
  } else if (!entry.drive.empty() && !entry.is_away()) {
    menu.divider();
    menu.add(_("Unmount this disk"), "media-eject-symbolic", [&] { host_.unmount(entry); });
  }
  if (entry.kind == Entry::Kind::Drive) menu.add(_("Information"), "dialog-information-symbolic", [&] { host_.tell(entry); });
  in_menu_ = true;
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
  in_menu_ = false;
}

void Screen::show_menu() {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  spot_->position(x, y);
  Menu menu;
  const auto symbol = [](const char *name) { return first_icon({name}, kMenuIcon); };
  if (host_.open_folder)
    menu.add(_("Open the desktop folder"), host_.open_folder, symbol("folder-symbolic"));
  if (host_.make_folder) menu.add(_("New folder"), host_.make_folder, symbol("folder-new-symbolic"));
  if (host_.open_terminal) menu.add(_("Open a terminal here"), host_.open_terminal, symbol("utilities-terminal-symbolic"));
  if (!places_.empty())
    menu.add(_("Arrange the icons"), "view-sort-ascending-symbolic", [this] {
      places_.forget();
      arrange();
    });
  if (settings_.available()) {
    menu.begin(_("Icons on the desktop"), first_icon({"user-desktop-symbolic"}, kMenuIcon));
    const std::array<std::pair<const char *, const char *>, 5> icons{{{kDesktopIcons, _("Files of the desktop folder")},
                                                                      {kDesktopDrives, _("Disks of this computer")},
                                                                      {kDesktopRemovable, _("Sticks and memory cards")},
                                                                      {kDesktopHome, _("Home folder")},
                                                                      {kDesktopTrash, _("Trash")}}};
    for (const auto &[setting, name] : icons)
      menu.add_check(name, settings_.on(setting), [this, setting = setting] { settings_.set(setting, !settings_.on(setting)); });
    menu.end();
    menu.divider();
    menu.add(_("Picture as the background…"), host_.choose_picture, symbol("image-x-generic-symbolic"));
    if (!settings_.text(kWallpaper).empty()) menu.add(_("Next background"), "go-next-symbolic", host_.next_picture);
    if (!style_.picture.empty()) {
      menu.begin(_("Fit of the picture"), first_icon({"zoom-fit-best-symbolic"}, kMenuIcon));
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
             symbol("preferences-desktop-wallpaper-symbolic"));
  }
  if (host_.open_settings) {
    menu.divider();
    menu.add(_("All settings"), host_.open_settings, symbol("preferences-system-symbolic"));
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
