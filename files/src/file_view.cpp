// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "file_view.hpp"

#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scrollbar.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/n_utf8.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <ctime>
#include <limits>
#include <map>
#include <utility>

#include "look.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "system_info.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kEdge = 12, kBar = 14;
constexpr int kTextLine = 17, kHead = 34;
// Around an icon; with the usual one a cell is 116 pixels wide and high.
constexpr int kBeforeText = 16, kCellMore = 60, kLeastCell = 96;
constexpr std::array<int, kIconSizes.size()> kListIcons{16, 18, 22, 28, 36, 48};  // the same steps in a list
constexpr int kBesideMore = 190, kBesideEdge = 8;

struct TextStyle {
  Dates dates = Dates::Plain;
  std::string own_date;
  bool thousands = false;
};
TextStyle &text_style() {
  static TextStyle style;
  return style;
}

std::string date_with(const char *format, const std::tm &date) {
  std::array<char, 200> text{};
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"  // strftime() reads no arguments but the date
  if (std::strftime(text.data(), text.size(), format, &date) == 0) return {};
#pragma GCC diagnostic pop
  return text.data();
}
constexpr int kWheel = 60;  // pixels for each step

// The start of the text that fits into a line, at a space if there is one.
std::string first_line(std::string &rest, int width) {
  if (n_width(rest.c_str()) <= width) return std::exchange(rest, {});
  std::size_t end = 0, space = 0;
  for (std::size_t i = 1; i < rest.size(); ++i) {
    constexpr unsigned kMask = 0xC0, kInside = 0x80;  // not between the bytes of one letter
    if ((static_cast<unsigned char>(rest[i]) & kMask) == kInside) continue;
    if (n_width(rest.substr(0, i).c_str()) > width) break;
    end = i;
    if (rest[i] == ' ') space = i;
  }
  if (space > 0) end = space;
  if (end == 0) return std::exchange(rest, {});
  std::string line = rest.substr(0, end);
  rest.erase(0, end + (space > 0 ? 1 : 0));
  return line;
}

}  // namespace

void use_texts_of(const Options &options) {
  text_style() = {options.dates, options.own_date, !options.binary_sizes};
}

std::string bytes_text(std::uint64_t bytes) { return nde::size_text(bytes, text_style().thousands); }

std::string time_text(std::int64_t time) {
  if (time <= 0) return {};
  const auto seconds = static_cast<std::time_t>(time), now = std::time(nullptr);
  std::tm local{}, today{};
  if (!localtime_r(&seconds, &local) || !localtime_r(&now, &today)) return {};
  const TextStyle &style = text_style();
  if (style.dates == Dates::Own) return date_with(style.own_date.c_str(), local);
  if (style.dates == Dates::Long) return date_with("%c", local);
  if (style.dates == Dates::Relative && seconds <= now) {
    constexpr int kWeek = 7;
    std::tm that_noon = local, noon = today;  // days are counted from noon, as some have another length
    that_noon.tm_hour = noon.tm_hour = 12;
    that_noon.tm_isdst = noon.tm_isdst = -1;
    constexpr double kDay = 24 * 60 * 60;
    const auto days = static_cast<int>(std::difftime(std::mktime(&noon), std::mktime(&that_noon)) / kDay + 0.5);
    // TRANSLATORS: the next three are times, for strftime()
    // xgettext:no-c-format
    if (days == 0) return date_with(_("Today %H:%M"), local);
    // xgettext:no-c-format
    if (days == 1) return date_with(_("Yesterday %H:%M"), local);
    // xgettext:no-c-format
    if (days > 0 && days < kWeek) return date_with(_("%A %H:%M"), local);
  }
  // TRANSLATORS: a date and a time, for strftime()
  // xgettext:no-c-format
  return date_with(_("%Y-%m-%d %H:%M"), local);
}

std::string things_text(std::uint64_t count) {
  constexpr std::uint64_t kMost = 1'000'000'000;
  const auto shown = static_cast<int>(std::min(count, kMost));
  return nde::format(ngettext("%d thing", "%d things", static_cast<unsigned long>(shown)), shown);
}

std::string kind_text(const Item &item, const nde::MimeTypes &types) {
  if (!item.address.empty()) return _("Network");
  if (item.folder) return _("Folder");
  static std::map<std::string, std::string> known;  // it is asked for with each drawing
  const auto [it, is_new] = known.try_emplace(item.type);
  if (is_new) {
    const char *locale = std::setlocale(LC_MESSAGES, nullptr);
    it->second = types.name_of(item.type, locale ? locale : "");
  }
  return it->second;
}

FileView::FileView(int x, int y, int w, int h, Host host, const nde::MimeTypes &types, const Options &options)
    : N_Group(x, y, w, h), host_(std::move(host)), types_(types), options_(options), thumbnails_([this] { redraw(); }) {
  bar_ = new N_Scrollbar(x + w - kBar, y, kBar, h);
  bar_->on([this] {
    top_ = bar_->value();
    end_naming(true);
    redraw();
  });
  end();
  resizable(nullptr);
}

FileView::~FileView() { Ntk::remove_timeout(on_dropped, this); }

int FileView::inner_width() const { return w() - kBar - 2 * kEdge; }
int FileView::icon_size() const {
  const auto step = static_cast<std::size_t>(look_.zoom);
  return list() ? kListIcons.at(step) : kIconSizes.at(step);
}

int FileView::row_height() const { return std::max(icon_size() + 12, 28); }
int FileView::cell_height() const { return beside() ? icon_size() + 2 * kBesideEdge : icon_size() + kCellMore; }
int FileView::least_cell_width() const {
  return beside() ? icon_size() + kBesideMore : std::max(icon_size() + kCellMore, kLeastCell);
}
int FileView::columns() const { return std::max(inner_width() / least_cell_width(), 1); }
int FileView::cell_width() const { return std::max(inner_width() / columns(), std::min(least_cell_width(), inner_width())); }
int FileView::content_top() const { return y() + (list() ? kHead : kEdge); }
int FileView::room_height() const { return h() - (list() ? kHead : 0); }

int FileView::content_height() const {
  return list() ? count() * row_height() + kEdge : (count() + columns() - 1) / columns() * cell_height() + 2 * kEdge;
}

FileView::Box FileView::box_of(int i) const {
  if (list()) return {x() + kEdge / 2, content_top() + i * row_height() - top_, w() - kBar - kEdge, row_height()};
  return {x() + kEdge + i % columns() * cell_width(), content_top() + i / columns() * cell_height() - top_, cell_width(),
          cell_height()};
}

std::vector<FileView::Column> FileView::list_columns() const {
  constexpr int kSize = 90, kType = 170, kTime = 150, kLeastName = 160;
  int right = x() + w() - kBar - kEdge;
  std::vector<Column> out;
  const auto add = [&](std::string name, Sort sort, int width) {
    if (right - width < x() + kEdge + kLeastName) return;  // the name needs the room
    right -= width;
    out.push_back({std::move(name), sort, right, width});
  };
  add(trash_ ? _("Deleted") : _("Changed"), Sort::Time, kTime);
  add(_("Size"), Sort::Size, kSize);
  add(trash_ ? _("From") : _("Type"), Sort::Type, kType);
  out.push_back({_("Name"), Sort::Name, x() + kEdge, right - x() - kEdge});
  return out;
}

FileView::Box FileView::text_box(int i) const {
  const Box box = box_of(i);
  constexpr int kField = 30;
  if (beside()) {
    const int left = box.x + kBesideEdge + icon_size() + 4;
    return {left, box.y + (box.h - kField) / 2, box.x + box.w - left - 4, kField};
  }
  if (!list()) return {box.x + 2, box.y + icon_size() + kBeforeText - 4, box.w - 4, kField};
  const int left = box.x + 10 + icon_size() + 6;
  return {left, box.y + 2, list_columns().back().w - (left - box.x), box.h - 4};
}

int FileView::item_at(int px, int py) const {
  if (py < y() + (list() ? kHead : 0) || py >= y() + h() || px < x() || px >= x() + w() - kBar) return -1;
  const int down = py - content_top() + top_;
  if (down < 0) return -1;
  int i = 0;
  if (list()) {
    i = down / row_height();
  } else {
    const int column = (px - x() - kEdge) / cell_width();
    if (px < x() + kEdge || column >= columns()) return -1;
    i = down / cell_height() * columns() + column;
  }
  return i < count() && box_of(i).has(px, py) ? i : -1;
}

void FileView::arrange() {
  bar_->resize(x() + w() - kBar, y() + (list() ? kHead : 0), kBar, room_height());
  scroll_to(top_);
}

void FileView::scroll_to(int top) {
  const int all = content_height(), room = room_height();
  top = std::clamp(top, 0, std::max(all - room, 0));
  if (top != top_) end_naming(true);
  top_ = top;
  bar_->value(top_, room, 0, std::max(all, room));
  bar_->linesize(kWheel);
  if (all > room) bar_->show();
  else bar_->hide();
  redraw();
}

void FileView::show_item(int i) {
  if (i < 0 || i >= count()) return;
  const Box box = box_of(i);
  const int above = y() + (list() ? kHead : 0) - box.y, below = box.y + box.h - y() - h();
  if (above > 0) scroll_to(top_ - above);
  else if (below > 0) scroll_to(top_ + below);
}

void FileView::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  arrange();
}

void FileView::set_items(std::vector<Item> items) {
  const std::filesystem::path at = cursor_ >= 0 ? item(cursor_).path : std::filesystem::path();
  items_ = std::move(items);
  Paths there;
  for (const Item &i : items_)
    if (selected_.contains(i.path)) there.insert(i.path);
  const bool others = there.size() != selected_.size();
  selected_ = std::move(there);
  const auto it = std::ranges::find(items_, at, &Item::path);
  cursor_ = it == items_.end() ? -1 : static_cast<int>(it - items_.begin());
  anchor_ = cursor_;
  if (name_ && std::ranges::find(items_, named_, &Item::path) == items_.end()) end_naming(false);
  if (name_) {  // others may have come before it
    const auto named = std::ranges::find(items_, named_, &Item::path);
    const Box box = text_box(static_cast<int>(named - items_.begin()));
    name_->resize(box.x, box.y, box.w, box.h);
  }
  held_ = Held::Nothing;
  rubber_.reset();
  drop_on_ = -1;
  thumbnails_.forget_waiting();
  arrange();
  if (others) host_.selected();
}

void FileView::set_look(const Look &look) {
  if (look == look_) return;
  end_naming(true);
  look_ = look;
  options_changed();
  show_item(cursor_);
}

void FileView::options_changed() {
  constexpr int kWide = 92, kHigh = 60, kFor = 56;  // of the pictures in place of the usual icon
  thumbnails_.room(icon_size() * kWide / kFor, icon_size() * kHigh / kFor);
  arrange();
}

void FileView::mark(bool on) {
  marked_ = on;
  redraw();
}

std::vector<Item> FileView::selected() const {
  std::vector<Item> out;
  for (const Item &i : items_)
    if (selected_.contains(i.path)) out.push_back(i);
  return out;
}

void FileView::changed_selection() {
  redraw();
  host_.selected();
}

void FileView::select(Paths paths) {
  selected_ = std::move(paths);
  const auto it = std::ranges::find_if(items_, [this](const Item &i) { return selected_.contains(i.path); });
  cursor_ = anchor_ = it == items_.end() ? -1 : static_cast<int>(it - items_.begin());
  show_item(cursor_);
  changed_selection();
}

void FileView::select_all() {
  for (const Item &i : items_) selected_.insert(i.path);
  changed_selection();
}

void FileView::select_others() {
  Paths others;
  for (const Item &i : items_)
    if (!selected_.contains(i.path)) others.insert(i.path);
  selected_ = std::move(others);
  changed_selection();
}

void FileView::to_top() {
  cursor_ = anchor_ = -1;
  selected_.clear();
  scroll_to(0);
}

// --- drawing -------------------------------------------------------------------

void FileView::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_push_clip(x(), y(), w(), h());
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_PLANE));
    const int top = y() + (list() ? kHead : 0);
    n_push_clip(x() + 1, top, w() - 2, y() + h() - top - 2);
    const int first = list() ? top_ / row_height() : std::max(top_ - kEdge, 0) / cell_height() * columns();
    for (int i = std::max(first, 0); i < count() && box_of(i).y < y() + h(); ++i) {
      if (list()) draw_line(i);
      else if (beside()) draw_beside(i);
      else draw_icon(i);
    }
    if (rubber_) {
      const Box &r = *rubber_;
      constexpr double kThrough = 0.2;  // as on the desktop
      n_color(N_Relief::rgb(RELIEF_ACCENT));
      n_alpha(kThrough);
      n_rectf(r.x, r.y, r.w, r.h);
      n_alpha(1);
      n_rect(r.x, r.y, r.w, r.h);
    }
    n_pop_clip();
    if (list()) draw_head();
    if (items_.empty()) {
      n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
      n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
      n_draw(nothing_.c_str(), x() + kEdge, y(), w() - 2 * kEdge, h(), NTK_ALIGN_CENTER | NTK_ALIGN_WRAP, nullptr, 0);
    }
    if (marked_ || (dragged_over_ && drop_on_ < 0)) {
      constexpr int kLine = 2;
      N_Theme::line_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::rgb(RELIEF_ACCENT), kLine);
    }
    n_pop_clip();
    draw_children();
  } else {
    if (name_) update_child(*name_);
    if (bar_->visible()) update_child(*bar_);
  }
}

void FileView::draw_head() {
  for (const Column &c : list_columns()) {
    n_font(look_.sort == c.sort ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    std::string text = c.name;
    if (look_.sort == c.sort) text += look_.backwards ? " ↓" : " ↑";
    const int inset = c.sort == Sort::Name ? icon_size() + 12 : 8;
    n_draw(nde::shortened(text, c.w - inset).c_str(), c.x + inset, y(), c.w - inset, kHead, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  }
  n_color(N_Relief::color(RELIEF_LINE));
  n_xyline(x() + kEdge, y() + kHead - 1, x() + w() - kEdge);
}

void FileView::draw_picture(int i, int px, int py, int pw, int ph, int size) {
  // Not of files in the network, which it would have to fetch whole.
  const bool pictures = !list() && (options_.pictures == Pictures::Everywhere || (options_.pictures == Pictures::Local && !far_));
  constexpr std::uint64_t kMiB = 1024 * 1024;
  const std::uint64_t biggest = options_.picture_size > 0 ? static_cast<std::uint64_t>(options_.picture_size) * kMiB
                                                          : std::numeric_limits<std::uint64_t>::max();
  N_Image *icon = pictures ? thumbnails_.of({item(i).path, item(i).type, item(i).size, item(i).time}, biggest) : nullptr;
  if (icon && options_.picture_frames) {
    n_color(N_Relief::color(RELIEF_LINE));
    n_rect(px + (pw - icon->w()) / 2 - 2, py + (ph - icon->h()) / 2 - 2, icon->w() + 4, icon->h() + 4);
  }
  for (const std::string &name : types_.icons_of(item(i).type))
    if (!icon) icon = nde::find_icon(name, size);
  if (!icon) icon = nde::generic_icon(size);
  if (icon) icon->draw(px + (pw - icon->w()) / 2, py + (ph - icon->h()) / 2);
}

void FileView::draw_ground(int i) {
  const Box box = box_of(i);
  const int edge = list() ? 0 : 2, x = box.x + edge, y = box.y + (list() ? 1 : 2), w = box.w - 2 * edge, h = box.h - (list() ? 2 : 4);
  const int radius = N_Relief::radius(RELIEF_RADIUS_KEY);
  if (is_selected(i)) N_Theme::fill_rounded(x, y, w, h, radius, N_Relief::rgb(RELIEF_CHOSEN));
  if (drop_on_ == i || (cursor_ == i && Ntk::focus() == this && N_Relief::focus_visible()))
    N_Theme::line_rounded(x, y, w, h, radius, N_Relief::rgb(RELIEF_ACCENT), 2);
}

void FileView::draw_use(const Item &of, int px, int py, int pw) {
  if (of.used < 0) return;
  constexpr int kHigh = 6;
  constexpr double kNearlyFull = 0.9;
  // On the ground of a chosen one as well as on the usual one the empty part has to be seen.
  const N_Color ground = n_color_average(N_Relief::color(RELIEF_TEXT), N_Relief::color(RELIEF_PLANE), 0.28F);
  N_Theme::fill_rounded(px, py, pw, kHigh, nde::corner_of(kHigh), ground);
  const double used = std::clamp(of.used, 0.0, 1.0);
  if (used > 0)
    N_Theme::fill_rounded(px, py, std::max(used * pw, static_cast<double>(kHigh)), kHigh, nde::corner_of(kHigh),
                          N_Relief::color(used > kNearlyFull ? RELIEF_DANGER : RELIEF_ACCENT));
}

void FileView::draw_icon(int i) {
  draw_ground(i);
  const Box box = box_of(i);
  const Item &it = item(i);
  const int text_top = icon_size() + kBeforeText;
  draw_picture(i, box.x, box.y + 6, box.w, text_top - 10, icon_size());
  draw_use(it, box.x + 14, box.y + text_top - 6, box.w - 28);
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  std::string rest = nde::printable(it.name);
  const int width = box.w - 12;
  std::array<std::string, 2> lines;
  if (it.note.empty()) {
    lines[0] = first_line(rest, width);
    lines[1] = nde::shortened(rest, width);
  } else {
    lines = {nde::shortened(rest, width), nde::shortened(nde::printable(it.note), width)};
  }
  int line = box.y + text_top;
  for (std::size_t k = 0; k < lines.size(); ++k) {
    n_color(N_Relief::color(it.hidden || (k > 0 && !it.note.empty()) ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT));
    if (!lines[k].empty()) n_draw(lines[k].c_str(), box.x + 6, line, width, kTextLine, NTK_ALIGN_CENTER | NTK_ALIGN_CLIP, nullptr, 0);
    line += kTextLine;
  }
}

void FileView::draw_beside(int i) {
  draw_ground(i);
  const Box box = box_of(i);
  const Item &it = item(i);
  draw_picture(i, box.x + kBesideEdge, box.y, icon_size(), box.h, icon_size());
  const int left = box.x + kBesideEdge + icon_size() + 8, width = box.x + box.w - left - 8;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  std::string note = it.note;
  if (note.empty()) note = it.folder ? kind_text(it, types_) : bytes_text(it.size);
  const bool two = box.h >= 2 * kTextLine;
  const int top = box.y + (box.h - (two ? 2 : 1) * kTextLine) / 2;
  n_color(N_Relief::color(it.hidden ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT));
  n_draw(nde::shortened(nde::printable(it.name), width).c_str(), left, top, width, kTextLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  if (!two) return;
  n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
  n_draw(nde::shortened(nde::printable(note), width).c_str(), left, top + kTextLine, width, kTextLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  draw_use(it, left, top + 2 * kTextLine + 2, width);
}

void FileView::draw_line(int i) {
  draw_ground(i);
  const Box box = box_of(i);
  draw_picture(i, box.x + 8, box.y, icon_size(), box.h, icon_size());
  const Item &it = item(i);
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  for (const Column &c : list_columns()) {
    std::string text;
    switch (c.sort) {
      case Sort::Name: text = it.name; break;
      case Sort::Size: text = it.folder && it.size == 0 ? std::string() : bytes_text(it.size); break;
      case Sort::Type:
        text = trash_ ? it.original.parent_path().string() : !it.note.empty() ? it.note : kind_text(it, types_);
        break;
      case Sort::Time: text = time_text(it.time); break;
    }
    const int inset = c.sort == Sort::Name ? icon_size() + 12 : 8, room = c.w - inset - 8;
    n_color(N_Relief::color(c.sort == Sort::Name && !it.hidden ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    n_draw(nde::shortened(nde::printable(text), room).c_str(), c.x + inset, box.y, room, box.h,
           NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  }
}

// --- the mouse -----------------------------------------------------------------

void FileView::click(int i) {
  const bool more = Ntk::event_ctrl() != 0, range = Ntk::event_shift() != 0;
  single_on_release_ = false;
  if (range && anchor_ >= 0) {
    if (!more) selected_.clear();
    for (int k = std::min(anchor_, i); k <= std::max(anchor_, i); ++k) selected_.insert(item(k).path);
  } else if (more) {
    if (selected_.erase(item(i).path) == 0) selected_.insert(item(i).path);
    anchor_ = i;
  } else {
    if (is_selected(i)) single_on_release_ = selected_.size() > 1;
    else selected_ = {item(i).path};
    anchor_ = i;
  }
  cursor_ = i;
  changed_selection();
}

bool FileView::press() {
  const int px = Ntk::event_x(), py = Ntk::event_y();
  if (list() && py < y() + kHead) {
    if (Ntk::event_button() == NTK_LEFT_MOUSE)
      for (const Column &c : list_columns())
        if (px >= c.x && px < c.x + c.w) host_.sort(c.sort);
    return true;
  }
  const int i = item_at(px, py);
  if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
    if (i < 0) selected_.clear();
    else if (!is_selected(i)) selected_ = {item(i).path};
    cursor_ = anchor_ = i;
    changed_selection();
    host_.menu(px, py);
    return true;
  }
  if (Ntk::event_button() == NTK_MIDDLE_MOUSE) {
    if (i >= 0) host_.open_aside(Item(item(i)));
    return true;
  }
  if (Ntk::event_button() != NTK_LEFT_MOUSE) return false;  // the window goes back with the others
  press_x_ = px;
  press_y_ = py + top_;
  if (i < 0) {
    if (!Ntk::event_ctrl() && !Ntk::event_shift()) selected_.clear();
    before_rubber_ = selected_;
    held_ = Held::Rubber;
    changed_selection();
    return true;
  }
  open_on_release_ = options_.single_click && !Ntk::event_ctrl() && !Ntk::event_shift();
  if (!open_on_release_ && Ntk::event_clicks() > 0 && i == cursor_ && !Ntk::event_ctrl() && !Ntk::event_shift()) {
    Ntk::event_clicks(0);  // a third click isn't a second double click
    held_ = Held::Nothing;
    selected_ = {item(i).path};
    changed_selection();
    host_.open();
    return true;
  }
  held_ = Held::Item;
  click(i);
  return true;
}

bool FileView::drag() {
  if (held_ == Held::Item) {
    if (Ntk::event_is_click() || selected_.empty()) return true;
    held_ = Held::Nothing;
    if (!item(cursor_).address.empty()) return true;  // a server is no file
    std::string addresses;
    for (const Item &i : selected()) addresses += nde::file_address(i.path) + "\r\n";
    Ntk::copy(addresses.data(), static_cast<int>(addresses.size()), 0);
    dragging_ = true;
    Ntk::dnd();  // returns when it is over
    dragging_ = false;
    return true;
  }
  if (held_ != Held::Rubber) return false;
  const int py = Ntk::event_y();
  constexpr int kStep = 20;  // beyond the edge it scrolls
  if (py < y()) scroll_to(top_ - kStep);
  if (py > y() + h()) scroll_to(top_ + kStep);
  const int from_y = press_y_ - top_, px = Ntk::event_x();
  rubber_ = Box{std::min(px, press_x_), std::min(py, from_y), std::abs(px - press_x_) + 1, std::abs(py - from_y) + 1};
  Paths now = before_rubber_;
  for (int i = 0; i < count(); ++i)
    if (box_of(i).meets(*rubber_)) now.insert(item(i).path);
  if (std::exchange(selected_, std::move(now)) != selected_) host_.selected();
  redraw();
  return true;
}

bool FileView::release() {
  if (held_ == Held::Item && std::exchange(open_on_release_, false) && cursor_ >= 0) {
    held_ = Held::Nothing;
    selected_ = {item(cursor_).path};
    changed_selection();
    host_.open();
    return true;
  }
  if (std::exchange(held_, Held::Nothing) == Held::Item && single_on_release_ && cursor_ >= 0) {
    selected_ = {item(cursor_).path};
    changed_selection();
  }
  rubber_.reset();
  redraw();
  return true;
}

// What is asked about it needs the mouse, which the drag still has.
void FileView::on_dropped(void *data) {
  auto *self = static_cast<FileView *>(data);
  constexpr double kAgain = 0.02;
  if (dragging_) return Ntk::add_timeout(kAgain, on_dropped, data);
  self->host_.drop(std::exchange(self->dropped_, {}), std::exchange(self->dropped_on_, {}));
}

int FileView::drop_target() const {
  const int i = item_at(Ntk::event_x(), Ntk::event_y());
  return i >= 0 && item(i).folder ? i : -1;
}

// --- the keyboard --------------------------------------------------------------

void FileView::go(int to, bool extend) {
  if (items_.empty()) return;
  to = std::clamp(to, 0, count() - 1);
  if (extend && anchor_ >= 0) {
    selected_.clear();
    for (int k = std::min(anchor_, to); k <= std::max(anchor_, to); ++k) selected_.insert(item(k).path);
  } else {
    selected_ = {item(to).path};
    anchor_ = to;
  }
  cursor_ = to;
  show_item(to);
  changed_selection();
}

// To the next one whose name begins like that.
void FileView::jump(const std::string &text) {
  constexpr auto kPause = std::chrono::milliseconds(900);
  const auto now = std::chrono::steady_clock::now();
  const bool again = now - typed_at_ < kPause;
  typed_ = again ? typed_ + text : text;
  typed_at_ = now;
  const int length = n_utf_nb_char(reinterpret_cast<const unsigned char *>(typed_.data()), static_cast<int>(typed_.size()));
  for (int k = 0; k < count(); ++k) {
    // The first letter goes on from the present one, more of them stay where they fit.
    const int i = (std::max(cursor_, 0) + k + (again || cursor_ < 0 ? 0 : 1)) % count();
    if (n_utf_strncasecmp(item(i).name.c_str(), typed_.c_str(), length) == 0) return go(i, false);
  }
}

bool FileView::key() {
  const int key = Ntk::event_key();
  if (name_) {
    if (key == NTK_Escape) end_naming(false);
    return key == NTK_Escape;
  }
  if (Ntk::event_state(NTK_ALT | NTK_META)) return false;
  const bool shift = Ntk::event_shift() != 0, control = Ntk::event_ctrl() != 0;
  const int line = list() ? 1 : columns(), page = std::max(room_height() / (list() ? row_height() : cell_height()), 1) * line;
  const int at = cursor_;
  switch (key) {
    case NTK_Up: go(at < 0 ? 0 : at - line < 0 ? at : at - line, shift); return true;
    case NTK_Down: go(at < 0 ? 0 : at + line, shift); return true;
    case NTK_Left: go(at < 0 ? 0 : at - 1, shift); return true;
    case NTK_Right: go(at + 1, shift); return true;
    case NTK_Page_Up: go(at - page, shift); return true;
    case NTK_Page_Down: go(at + page, shift); return true;
    case NTK_Home: go(0, shift); return true;
    case NTK_End: go(count() - 1, shift); return true;
    case NTK_Enter: case NTK_KP_Enter:
      if (selected_.empty()) return false;
      host_.open();
      return true;
    case NTK_Escape:
      if (selected_.empty() || pass_escape_) return false;
      selected_.clear();
      changed_selection();
      return true;
    default: break;
  }
  const std::string text(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length()));
  if (control || text.empty() || static_cast<unsigned char>(text[0]) <= ' ' || text[0] == '\x7f' || text == "/") return false;  // the last begins a path
  jump(text);
  return true;
}

int FileView::handle(int event) {
  if (name_ && Ntk::event_inside(name_) && (event == NTK_PUSH || event == NTK_DRAG || event == NTK_RELEASE))
    return N_Group::handle(event);
  switch (event) {
    case NTK_FOCUS:
      host_.used();
      if (name_) return name_->take_focus();
      redraw();
      return 1;
    case NTK_UNFOCUS: redraw(); return 1;
    case NTK_KEYBOARD: return key() ? 1 : 0;
    case NTK_PUSH:
      if (bar_->visible() && Ntk::event_inside(bar_)) break;
      end_naming(true);
      take_focus();
      host_.used();
      return press() ? 1 : 0;
    case NTK_DRAG: return drag() ? 1 : N_Group::handle(event);
    case NTK_RELEASE: return release() ? 1 : 0;
    case NTK_MOUSEWHEEL:
      if (Ntk::event_dy() == 0) return 0;
      scroll_to(top_ + Ntk::event_dy() * kWheel);
      return 1;
    case NTK_DND_ENTER: case NTK_DND_DRAG:
      dragged_over_ = true;
      if (const int on = drop_target(); on != drop_on_ || event == NTK_DND_ENTER) {
        drop_on_ = on;
        redraw();
      }
      return 1;
    case NTK_DND_LEAVE:
      dragged_over_ = false;
      drop_on_ = -1;
      redraw();
      return 1;
    case NTK_DND_RELEASE: return 1;  // what it is comes with the next event
    case NTK_PASTE: {
      if (!std::exchange(dragged_over_, false)) return 0;
      const int on = std::exchange(drop_on_, -1);
      const std::filesystem::path folder = on >= 0 && on < count() ? item(on).path : std::filesystem::path();
      const auto files = nde::files_from_addresses(std::string(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())));
      redraw();
      if (files.empty()) return 1;
      dropped_ = files;
      dropped_on_ = folder;
      Ntk::add_timeout(0, on_dropped, this);
      return 1;
    }
    default: break;
  }
  return N_Group::handle(event);
}

// --- names ---------------------------------------------------------------------

void FileView::ask_name(const std::filesystem::path &file) {
  end_naming(false);
  const auto it = std::ranges::find(items_, file, &Item::path);
  if (it == items_.end()) return;
  const auto index = static_cast<int>(it - items_.begin());
  select({file});
  const Box box = text_box(index);
  named_ = file;
  begin();
  name_ = new N_Input(box.x, box.y, box.w, box.h);
  end();
  name_->value(it->name.c_str());
  // The part before the ending is what one wants to change.
  const auto stem = static_cast<int>(std::filesystem::path(it->name).stem().string().size());
  name_->insert_position(it->folder ? static_cast<int>(it->name.size()) : stem, 0);
  name_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  name_->on([this] { end_naming(true); });
  name_->take_focus();
  redraw();
}

void FileView::end_naming(bool take) {
  if (!name_) return;
  const std::string name = name_->value();
  N_Input *old = std::exchange(name_, nullptr);
  old->hide();
  take_focus();
  Ntk::delete_widget(old);  // later, as this may be its own callback
  redraw();
  const std::filesystem::path file = std::exchange(named_, {});
  if (!take || name.empty()) return;
  const auto it = std::ranges::find(items_, file, &Item::path);
  if (it != items_.end() && name != it->name) host_.rename(Item(*it), name);
}

}  // namespace nexo
