// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screen: where letters go, how lines scroll, wrap and come back.
#include "terminal.hpp"

#include <algorithm>
#include <utility>

namespace nexo::vt {

namespace {

constexpr int kTab = 8;
constexpr std::size_t kMostClusters = 1U << 16, kLongestCluster = 16;

// DEC's line drawings, for "_" to "~".
constexpr char32_t kGraphics[] = U"\u00a0◆▒␉␌␍␊°±␤␋┘┐┌└┼⎺⎻─⎼⎽├┤┴┬│≤≥π≠£·";

}  // namespace

void Terminal::Ring::reset(std::size_t capacity) {
  lines_.assign(capacity, {});
  first_ = count_ = 0;
}

Line &Terminal::Ring::grow() { return lines_[place(count_++)]; }

Terminal::Terminal(int columns, int rows, int history)
    : columns_(std::max(columns, 1)), rows_(std::max(rows, 1)), history_(std::max(history, 0)) {
  lines_.reset(static_cast<std::size_t>(history_ + rows_));
  for (int i = 0; i < rows_; ++i) lines_.grow().cells.assign(static_cast<std::size_t>(columns_), {});
  reset();
}

void Terminal::set_habits(const Habits &habits) {
  habits_ = habits;
  joins_ = habits.join_emoji;
}

Line &Terminal::row(int y) { return row_to(y, columns_); }

Line &Terminal::row_to(int y, int end) {
  Line &line = alternate_ ? other_[static_cast<std::size_t>(y)] : lines_[lines_.size() - static_cast<std::size_t>(rows_ - y)];
  line.used = std::max(line.used, end);
  return line;
}

const Line &Terminal::line(int index) const {
  const auto i = static_cast<std::size_t>(index);
  return alternate_ ? other_[i] : lines_[i];
}

// Before something is written up to or from x: half a wide letter can't stay.
void Terminal::split_wide(Line &line, int x) {
  if (x <= 0 || x >= columns_) return;
  Cell *cell = &line.cells[static_cast<std::size_t>(x)];
  if (!(cell->attributes & kWideRest)) return;
  for (Cell *half : {cell - 1, cell}) {
    half->ch = 0;
    half->attributes = static_cast<std::uint16_t>(half->attributes & ~(kWide | kWideRest));
  }
}

void Terminal::ascii(const char *text, std::size_t count) {
  while (count > 0) {
    if (pending_wrap_) wrap_line();
    const int end = text_end();
    const int now = static_cast<int>(std::min(count, static_cast<std::size_t>(end - x_)));
    Line &line = row_to(y_, x_ + now);
    split_wide(line, x_);
    split_wide(line, x_ + now);
    Cell *cell = line.cells.data() + x_;
    Cell letter{.ch = 0, .fg = pen_.fg, .bg = pen_.bg, .attributes = pen_.attributes, .link = pen_.link};
    for (int i = 0; i < now; ++i) {
      letter.ch = static_cast<unsigned char>(text[i]);
      cell[i] = letter;
    }
    last_ = static_cast<unsigned char>(text[now - 1]);
    text += now;
    count -= static_cast<std::size_t>(now);
    x_ += now;
    if (x_ < end) continue;
    x_ = end - 1;
    pending_wrap_ = wrap_;
    if (!wrap_ && count > 0) {  // all the rest is written over the last place
      text += count - 1;
      count = 1;
    }
  }
  after_x_ = x_;
  after_y_ = y_;
}

void Terminal::wrap_line() {
  if (!narrow()) row_to(y_, 0).wrapped = true;
  const int start = text_start();
  line_feed();
  x_ = start;
  pending_wrap_ = false;
}

void Terminal::put(char32_t c) {
  constexpr char32_t kFirstGraphic = 0x5f, kLastGraphic = 0x7e;
  if (graphics_[static_cast<std::size_t>(charset_)] && c >= kFirstGraphic && c <= kLastGraphic)
    c = kGraphics[c - kFirstGraphic];
  int width = width_of(c);
  if (width < 0) return;
  if (width == 0 || joins(c)) return combine(c);
  if (habits_.ambiguous_wide && is_ambiguous(c)) width = 2;
  width = std::min(width, columns_);
  if (pending_wrap_ || (x_ + width > text_end() && wrap_)) wrap_line();
  const int end = text_end();
  x_ = std::max(std::min(x_, end - width), 0);
  Line &line = row_to(y_, insert_ ? columns_ : x_ + width);
  if (insert_ && x_ + width < end) {
    split_wide(line, x_);
    split_wide(line, end - width);
    split_wide(line, end);
    const auto from = line.cells.begin();
    std::move_backward(from + x_, from + end - width, from + end);
  } else {
    split_wide(line, x_);
    split_wide(line, x_ + width);
  }
  Cell *cell = line.cells.data() + x_;
  *cell = {.ch = c, .fg = pen_.fg, .bg = pen_.bg, .attributes = pen_.attributes, .link = pen_.link};
  if (width == 2) {
    cell[1] = {.ch = 0, .fg = pen_.fg, .bg = pen_.bg,
               .attributes = static_cast<std::uint16_t>(pen_.attributes | kWideRest), .link = pen_.link};
    cell->attributes |= kWide;
  }
  last_ = c;
  x_ += width;
  if (x_ >= end) {
    x_ = end - 1;
    pending_wrap_ = wrap_;
  }
  after_x_ = x_;
  after_y_ = y_;
}

int Terminal::last_letter() const {
  int x = pending_wrap_ ? x_ : x_ - 1;
  const auto &cells = line(line_count() - rows_ + y_).cells;
  if (x > 0 && cells[static_cast<std::size_t>(x)].attributes & kWideRest) --x;
  return x;
}

std::u32string Terminal::letter_text(const Cell &cell) const {
  if (is_cluster(cell.ch)) return clusters_[cell.ch - kClusters];
  return std::u32string(1, cell.ch && cell.ch < kTiles ? cell.ch : U' ');
}

// Whether it is a part of the emoji that was just written: a colour of the
// skin, the other half of a flag, or what follows a joiner.
bool Terminal::joins(char32_t c) const {
  constexpr char32_t kJoiner = 0x200d;
  const bool skin = c >= 0x1f3fb && c <= 0x1f3ff, flag = c >= 0x1f1e6 && c <= 0x1f1ff;
  if (!joins_ || c < 0x2190 || (!skin && !flag && !may_be_emoji(c))) return false;
  if (x_ != after_x_ || y_ != after_y_) return false;
  const int x = last_letter();
  if (x < 0) return false;
  const Cell &cell = line(line_count() - rows_ + y_).cells[static_cast<std::size_t>(x)];
  if (!is_cluster(cell.ch)) {
    if (flag) return cell.ch >= 0x1f1e6 && cell.ch <= 0x1f1ff;
    return skin && cell.ch < kClusters && cell.ch >= 0x261d && may_be_emoji(cell.ch);
  }
  const std::u32string &text = clusters_[cell.ch - kClusters];
  return (text.back() == kJoiner && may_be_emoji(text[0])) || (skin && may_be_emoji(text.back()));
}

// A letter that turned out to be an emoji takes two places, if there is one more.
void Terminal::widen(int x) {
  Line &line = row(y_);
  Cell &cell = line.cells[static_cast<std::size_t>(x)];
  if (cell.attributes & kWide || x != x_ - 1 || x_ >= text_end()) return;
  split_wide(line, x_ + 1);
  cell.attributes |= kWide;
  Cell &rest = line.cells[static_cast<std::size_t>(x_)];
  rest = cell;
  rest.ch = 0;
  rest.attributes = static_cast<std::uint16_t>((cell.attributes & ~kWide) | kWideRest);
  if (++x_ == text_end()) {
    --x_;
    pending_wrap_ = wrap_;
  }
}

// A mark belongs to the letter before it.
void Terminal::combine(char32_t c) {
  const int x = last_letter();
  if (x < 0) return;
  Cell &cell = row(y_).cells[static_cast<std::size_t>(x)];
  std::u32string text = letter_text(cell);
  if (text.size() >= kLongestCluster) return;
  text += c;
  constexpr char32_t kAsEmoji = 0xfe0f;
  if (joins_ && (width_of(c) > 0 || (c == kAsEmoji && may_be_emoji(text[0])))) widen(x);
  after_x_ = x_;
  after_y_ = y_;
  const auto known = cluster_numbers_.find(text);
  if (known != cluster_numbers_.end()) {
    cell.ch = known->second;
    return;
  }
  if (clusters_.size() >= kMostClusters) return;  // without the mark it can still be read
  cell.ch = kClusters + static_cast<char32_t>(clusters_.size());
  cluster_numbers_.emplace(text, cell.ch);
  clusters_.push_back(std::move(text));
}

void Terminal::erase(int y, int from, int to, bool keep) {
  from = std::clamp(from, 0, columns_);
  to = std::clamp(to, from, columns_);
  const Cell with = blank();
  if (keep) {
    for (int x = from; x < to; ++x) {
      Line &line = row(y);
      if (line.cells[static_cast<std::size_t>(x)].attributes & kProtected) continue;
      split_wide(line, x);
      split_wide(line, x + 1);
      line.cells[static_cast<std::size_t>(x)] = with;
    }
    return;
  }
  const bool empty = with == Cell{};
  Line &line = row_to(y, empty ? 0 : to);
  split_wide(line, from);
  split_wide(line, to);
  const int end = empty ? std::max(std::min(to, line.used), from) : to;
  std::fill(line.cells.begin() + from, line.cells.begin() + end, with);
  if (empty && to >= line.used) line.used = std::min(line.used, from);
  if (to == columns_) line.wrapped = false;
}

void Terminal::erase_rows(int from, int to, bool keep) {
  for (int y = from; y < to; ++y) erase(y, 0, columns_, keep);
}

void Terminal::line_feed() {
  if (y_ == bottom_) {
    if (between_sides()) scroll_up(top_, bottom_, 1);
  } else if (y_ < rows_ - 1) {
    ++y_;
  }
}

// To the left; from the start of a line to the end of the one before, if a program wants that.
void Terminal::move_back(int count) {
  if (!wrap_ || (!reverse_wrap_ && !reverse_wrap_further_)) {
    x_ = std::max(x_ - count, text_start());
    pending_wrap_ = false;
    return;
  }
  if (pending_wrap_) --count;
  pending_wrap_ = false;
  for (count = std::min(count, columns_ * rows_); count > 0; --count) {
    if (x_ > text_start()) {
      --x_;
      continue;
    }
    if (reverse_wrap_further_) {
      y_ = y_ == top_ ? bottom_ : y_ == 0 ? rows_ - 1 : y_ - 1;
    } else {
      if (y_ == 0 || y_ == top_ || !row_to(y_ - 1, 0).wrapped) return;
      --y_;
    }
    x_ = right_;
  }
}

void Terminal::shift_part(int top, int bottom, int count) {
  const int height = bottom - top + 1;
  const int way = count < 0 ? -1 : 1;
  count = std::min(std::abs(count), height);
  for (int y = top; y <= bottom; ++y) {
    split_wide(row(y), left_);
    split_wide(row(y), right_ + 1);
  }
  for (int i = 0; i < height - count; ++i) {
    const int to = way > 0 ? top + i : bottom - i;
    const auto from = row(to + way * count).cells.begin();
    std::copy(from + left_, from + right_ + 1, row(to).cells.begin() + left_);
  }
  for (int i = 0; i < count; ++i) erase(way > 0 ? bottom - i : top + i, left_, right_ + 1);
}

void Terminal::shift_columns(int x, int top, int bottom, int count) {
  const int end = right_ + 1, n = std::min(std::abs(count), end - x);
  if (n <= 0) return;
  for (int y = top; y <= bottom; ++y) {
    Line &line = row(y);
    split_wide(line, x);
    split_wide(line, end);
    const auto cells = line.cells.begin();
    if (count > 0) {
      split_wide(line, end - n);
      std::move_backward(cells + x, cells + end - n, cells + end);
      erase(y, x, x + n);
    } else {
      split_wide(line, x + n);
      std::move(cells + x + n, cells + end, cells + x);
      erase(y, end - n, end);
    }
  }
}

void Terminal::clear_margins() {
  top_ = left_ = 0;
  bottom_ = rows_ - 1;
  right_ = columns_ - 1;
}

void Terminal::scroll_up(int top, int bottom, int count, bool into_history) {
  count = std::clamp(count, 0, bottom - top + 1);
  if (narrow()) return shift_part(top, bottom, count);
  if (alternate_ || top > 0 || !into_history) {
    move_images(top, bottom, count);
    const auto first = [this](int y) {
      return alternate_ ? static_cast<std::size_t>(y) : lines_.size() - static_cast<std::size_t>(rows_ - y);
    };
    for (int y = top; y + count <= bottom; ++y) {
      Line &to = alternate_ ? other_[first(y)] : lines_[first(y)];
      Line &from = alternate_ ? other_[first(y + count)] : lines_[first(y + count)];
      std::swap(to, from);
    }
    return erase_rows(bottom - count + 1, bottom + 1);
  }
  // The topmost ones go into the history.
  if (bottom < rows_ - 1)
    for (Placement &p : placements_[0])
      if (row_of(p) > bottom) p.line += count;
  for (int i = 0; i < count; ++i) {
    if (lines_.full()) {
      lines_.drop_first();
      ++dropped_;
    }
    lines_.grow().cells.resize(static_cast<std::size_t>(columns_));
    erase(rows_ - 1, 0, columns_);
    for (std::size_t at = lines_.size() - 1, end = lines_.size() - static_cast<std::size_t>(rows_ - bottom); at > end; --at)
      std::swap(lines_[at], lines_[at - 1]);  // what is below the region stays
  }
}

void Terminal::scroll_down(int top, int bottom, int count) {
  count = std::clamp(count, 0, bottom - top + 1);
  if (narrow()) return shift_part(top, bottom, -count);
  move_images(top, bottom, -count);
  for (int y = bottom; y - count >= top; --y) std::swap(row(y), row(y - count));
  erase_rows(top, top + count);
}

void Terminal::move_to(int x, int y) {
  const int from = origin_ ? top_ : 0, to = origin_ ? bottom_ : rows_ - 1;
  x_ = std::clamp(x, origin_ ? left_ : 0, origin_ ? right_ : columns_ - 1);
  y_ = std::clamp(y, from, to);
  pending_wrap_ = false;
}

void Terminal::next_tab(int count) {
  if (pending_wrap_ && count > 0) return;  // the line is full; what comes next is in the next one
  const int step = count < 0 ? -1 : 1;
  const int first = origin_ ? left_ : 0, last = text_end() - 1;
  for (int left = std::min(std::abs(count), columns_); left > 0; --left) {
    int x = x_ + step;
    while (x > first && x < last && !tabs_[static_cast<std::size_t>(x)]) x += step;
    x_ = std::clamp(x, first, last);
  }
  pending_wrap_ = false;
}

void Terminal::save_cursor() {
  (alternate_ ? saved_other_ : saved_) = {.x = x_, .y = y_, .pen = pen_, .origin = origin_,
                                          .pending_wrap = pending_wrap_, .graphics = graphics_, .charset = charset_};
}

void Terminal::restore_cursor() {
  const Saved &from = alternate_ ? saved_other_ : saved_;
  pen_ = from.pen;
  origin_ = from.origin;
  graphics_ = from.graphics;
  charset_ = from.charset;
  x_ = std::clamp(from.x, 0, columns_ - 1);
  y_ = std::clamp(from.y, 0, rows_ - 1);
  pending_wrap_ = from.pending_wrap && x_ == columns_ - 1;
}

void Terminal::set_alternate(bool on, bool clear) {
  if (on == alternate_) return;
  if (on) {
    alternate_ = true;
    if (other_.empty() || clear) {
      placements_[1].clear();
      other_.resize(static_cast<std::size_t>(rows_));
      for (Line &line : other_) {
        line.cells.assign(static_cast<std::size_t>(columns_), blank());
        line.used = columns_;
        line.wrapped = false;
      }
    }
  } else {
    alternate_ = false;
  }
  clear_margins();
  pending_wrap_ = false;
}

void Terminal::clear_history() {
  if (alternate_) return;
  while (history() > 0) {
    lines_.drop_first();
    ++dropped_;
  }
  std::erase_if(placements_[0], [this](const Placement &p) { return p.line + p.rows <= dropped_; });
}

void Terminal::resize(int columns, int rows, bool at_prompt) {
  columns = std::max(columns, 1);
  rows = std::max(rows, 1);
  if (columns == columns_ && rows == rows_) return;
  reflow(columns, rows, at_prompt && !alternate_);
  if (!other_.empty()) {
    other_.resize(static_cast<std::size_t>(rows));
    for (Line &line : other_) {
      line.cells.resize(static_cast<std::size_t>(columns));
      line.used = columns;
      line.wrapped = false;
      Cell &last = line.cells.back();
      if (last.attributes & kWide) last = {};
    }
  }
  columns_ = columns;
  rows_ = rows;
  clear_margins();
  x_ = std::min(x_, columns_ - 1);
  y_ = std::min(y_, rows_ - 1);
  pending_wrap_ = false;
  const std::size_t before = tabs_.size();
  tabs_.resize(static_cast<std::size_t>(columns_));
  for (std::size_t i = before; i < tabs_.size(); ++i) tabs_[i] = i % kTab == 0;
}

// The main screen and its history, wrapped for another width.
void Terminal::reflow(int columns, int rows, bool at_prompt) {
  int &cursor_x = alternate_ ? saved_.x : x_, &cursor_y = alternate_ ? saved_.y : y_;
  const std::size_t cursor_line = lines_.size() - static_cast<std::size_t>(rows_ - std::min(cursor_y, rows_ - 1));
  const auto is_empty = [](const Line &line) {
    return std::ranges::all_of(line.cells, [](const Cell &c) { return c == Cell{}; });
  };
  while (lines_.size() > cursor_line + 1 && is_empty(lines_[lines_.size() - 1])) lines_.drop_last();

  // From here on lines are cut off instead: those of the prompt.
  std::size_t uncut = lines_.size();
  if (at_prompt) {
    uncut = cursor_line;
    while (uncut > 0 && lines_[uncut - 1].wrapped) --uncut;
    if (const std::int64_t told = prompt_ - dropped_; prompt_ >= 0 && told >= 0 && told < static_cast<std::int64_t>(uncut) &&
                                                      static_cast<std::int64_t>(cursor_line) - told < rows_)
      uncut = static_cast<std::size_t>(told);
  }
  prompt_ = -1;  // the shell tells it again

  Ring before = std::move(lines_);
  lines_ = {};
  lines_.reset(static_cast<std::size_t>(history_) + static_cast<std::size_t>(rows));
  const auto width = static_cast<std::size_t>(columns);
  std::int64_t new_cursor_line = 0;  // counted from the first line that ever was
  const auto grow = [&]() -> Line & {
    if (lines_.full()) {
      lines_.drop_first();
      ++dropped_;
    }
    Line &line = lines_.grow();
    line.cells.assign(width, {});
    line.used = columns;
    line.wrapped = false;
    return line;
  };
  // Where the lines with images go.
  std::vector<std::pair<Placement *, std::int64_t>> moved;
  const std::int64_t first_before = dropped_;

  std::vector<Cell> text;  // of lines that belong together
  for (std::size_t i = 0; i < before.size();) {
    text.clear();
    std::size_t cursor_at = std::string::npos;
    std::vector<std::pair<Placement *, std::size_t>> images;
    for (bool more = true; more && i < before.size(); ++i) {
      const Line &line = before[i];
      if (i == cursor_line) cursor_at = text.size() + static_cast<std::size_t>(std::min(cursor_x, columns_ - 1));
      for (Placement &p : placements_[0])
        if (p.line == first_before + static_cast<std::int64_t>(i)) images.emplace_back(&p, text.size());
      text.insert(text.end(), line.cells.begin(), line.cells.end());
      // Images made of pieces are cut off: wrapped they would be nothing.
      if (!tilings_.empty() && line.cells.size() > width)
        for (auto cell = text.end() - static_cast<std::ptrdiff_t>(line.cells.size() - width); cell != text.end(); ++cell)
          if (cell->ch >= kTiles) *cell = {};
      more = line.wrapped && i < uncut;
      if (i >= uncut && text.size() > width) {
        text.resize(width);
        if (text.back().attributes & kWide) text.back() = {};
        if (cursor_at != std::string::npos) cursor_at = std::min(cursor_at, width - 1);
      }
      // A wide letter had no room in the last column.
      if (more && i + 1 < before.size() && text.back() == Cell{} && before[i + 1].cells.front().attributes & kWide)
        text.pop_back();
    }
    while (!text.empty() && text.back() == Cell{}) text.pop_back();
    if (cursor_at != std::string::npos && text.size() < cursor_at) text.resize(cursor_at);

    std::size_t at = 0;
    do {
      Line &line = grow();
      std::size_t count = std::min(width, text.size() - at);
      if (count == width && width > 1 && text[at + count - 1].attributes & kWide) --count;
      std::copy_n(text.begin() + static_cast<std::ptrdiff_t>(at), count, line.cells.begin());
      if (width == 1 && line.cells[0].attributes & (kWide | kWideRest)) line.cells[0] = {};
      const bool last = at + count >= text.size();
      line.wrapped = !last;
      if (cursor_at != std::string::npos && cursor_at >= at && (cursor_at < at + count || last)) {
        cursor_x = static_cast<int>(std::min(cursor_at - at, width - 1));
        new_cursor_line = dropped_ + static_cast<std::int64_t>(lines_.size()) - 1;
      }
      for (const auto &[placement, offset] : images)
        if (offset >= at && (offset < at + count || last))
          moved.emplace_back(placement, dropped_ + static_cast<std::int64_t>(lines_.size()) - 1);
      at += count;
    } while (at < text.size());
  }
  while (lines_.size() < static_cast<std::size_t>(rows)) grow();
  for (const auto &[placement, line] : moved) placement->line = line;
  const std::int64_t first = dropped_ + static_cast<std::int64_t>(lines_.size()) - rows;
  cursor_y = static_cast<int>(std::clamp<std::int64_t>(new_cursor_line - first, 0, rows - 1));
}

void Terminal::soft_reset() {
  pen_ = {};
  tab_wraps_ = side_margins_ = reverse_wrap_ = reverse_wrap_further_ = false;
  protection_ = Protection::Off;
  origin_ = insert_ = new_line_ = pending_wrap_ = reversed_ = cursor_keys_ = held_back_ = false;
  wrap_ = cursor_visible_ = true;
  graphics_ = {};
  charset_ = 0;
  cursor_ = CursorForm::Block;
  cursor_blinks_ = false;
  clear_margins();
  saved_ = saved_other_ = {};
}

void Terminal::reset() {
  set_alternate(false, false);
  other_.clear();
  soft_reset();
  bracketed_paste_ = focus_events_ = sixel_still_ = sixel_beside_ = false;
  joins_ = habits_.join_emoji;
  for (auto &list : placements_) list.clear();
  images_.clear();
  image_bytes_ = 0;
  unread_.reset();
  saved_modes_.clear();
  wheel_as_keys_ = true;
  mouse_ = MouseMode::Off;
  mouse_format_ = MouseFormat::Old;
  palette_ = user_palette_;
  ++palette_changes_;
  tabs_.assign(static_cast<std::size_t>(columns_), false);
  for (std::size_t i = 0; i < tabs_.size(); i += kTab) tabs_[i] = true;
  erase_rows(0, rows_);
  x_ = y_ = 0;
}

void Terminal::set_palette(const Palette &palette) {
  user_palette_ = palette_ = palette;
  ++palette_changes_;
}

void Terminal::copy_view(int scrolled, Frame &frame) const {
  scrolled = std::clamp(scrolled, 0, history());
  const int first = line_count() - rows_ - scrolled;
  frame.columns = columns_;
  frame.rows = rows_;
  frame.first_line = dropped_ + first;
  frame.history = history();
  frame.clusters.clear();
  frame.cells.resize(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_));
  auto to = frame.cells.begin();
  for (int y = 0; y < rows_; ++y) to = std::ranges::copy(line(first + y).cells, to).out;
  if (!clusters_.empty())
    for (const Cell &cell : frame.cells)
      if (is_cluster(cell.ch)) frame.clusters.try_emplace(cell.ch, clusters_[cell.ch - kClusters]);
  collect_images(first, frame);
  frame.cursor_x = x_;
  frame.cursor_y = y_ + scrolled;
  frame.cursor_visible = cursor_visible_;
  frame.cursor_blinks = cursor_blinks_;
  frame.cursor = cursor_;
  frame.reversed = reversed_;
}

bool Terminal::sound() const {
  for (int i = 0; i < line_count(); ++i) {
    const Line &line = this->line(i);
    if (line.cells.size() != static_cast<std::size_t>(columns_) || line.used < 0 || line.used > columns_) return false;
    if (std::any_of(line.cells.begin() + line.used, line.cells.end(), [](const Cell &c) { return c != Cell{}; }))
      return false;
  }
  return true;
}

}  // namespace nexo::vt
