// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where pictures are on the screen: Sixel, and the protocol of kitty
// (https://sw.kovidgoyal.net/kitty/graphics-protocol/).
#include "images.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

#include "terminal.hpp"

namespace nexo::vt {

namespace {

constexpr std::size_t kMostBytes = std::size_t{128} << 20;    // of all pictures, for each way
constexpr std::size_t kMostUnread = std::size_t{96} << 20;    // of one that comes in parts
constexpr std::size_t kMostPlacements = 4096;
constexpr int kMostLetters = 4096;  // that one image covers, in each direction
constexpr std::uint32_t kOwnIds = 1U << 31;  // from here on we give them

int pieces(int length, int piece) { return (length + piece - 1) / piece; }

// One command of kitty's: "a=T,f=100,...".
struct Command {
  std::array<std::uint32_t, 128> numbers{};
  std::array<char, 128> letters{};
  int depth = 0;  // z, the only one that may be below 0

  std::uint32_t number(char key) const { return numbers[static_cast<std::size_t>(key)]; }
  int small(char key) const { return static_cast<int>(std::min<std::uint32_t>(number(key), 100000)); }
  char letter(char key, char otherwise) const {
    const char out = letters[static_cast<std::size_t>(key)];
    return out ? out : otherwise;
  }
};

Command parse(std::string_view keys) {
  Command out;
  while (!keys.empty()) {
    const std::string_view one = keys.substr(0, keys.find(','));
    keys.remove_prefix(std::min(one.size() + 1, keys.size()));
    if (one.size() < 3 || one[1] != '=' || static_cast<unsigned char>(one[0]) >= out.letters.size()) continue;
    const auto key = static_cast<std::size_t>(one[0]);
    const char *const from = one.data() + 2, *const to = one.data() + one.size();
    out.letters[key] = *from;
    if (one[0] == 'z') std::from_chars(from, to, out.depth);
    else std::from_chars(from, to, out.numbers[key]);
  }
  return out;
}

}  // namespace

void Terminal::set_letter_size(int width, int height) {
  letter_width_ = std::max(width, 1);
  letter_height_ = std::max(height, 1);
}

// --- Sixel

void Terminal::show_sixel(std::string_view data) {
  const ImagePtr image = decode_sixel(data);
  if (!image) return;
  Tiling tiling{.first = next_tile_, .columns = pieces(image->width, letter_width_),
                .rows = pieces(image->height, letter_height_), .piece_width = letter_width_,
                .piece_height = letter_height_, .image = image};
  const std::uint64_t count = static_cast<std::uint64_t>(tiling.columns) * static_cast<std::uint64_t>(tiling.rows);
  if (next_tile_ + count > 0xffffffffU) {  // after very many pictures the numbers begin again
    forget_tiles();
    tiling.first = next_tile_;
  }
  next_tile_ += static_cast<char32_t>(count);
  tile_bytes_ += image->pixels.size();
  while (tile_bytes_ > kMostBytes && !tilings_.empty()) {
    tile_bytes_ -= tilings_.front().image->pixels.size();
    tilings_.erase(tilings_.begin());
  }
  const bool still = sixel_still_;  // from the top left, and nothing scrolls
  const int start = still ? 0 : x_, end = std::min(start + tiling.columns, still ? columns_ : text_end());
  for (int i = 0; i < tiling.rows && (!still || i < rows_); ++i) {
    Line &line = row_to(still ? i : y_, end);
    split_wide(line, start);
    split_wide(line, end);
    for (int x = start; x < end; ++x)
      line.cells[static_cast<std::size_t>(x)] = {
          .ch = tiling.first + static_cast<char32_t>(i * tiling.columns + x - start), .bg = pen_.bg};
    if (!still && i + 1 < tiling.rows) line_feed();
  }
  tilings_.push_back(std::move(tiling));
  if (still) return;
  pending_wrap_ = false;
  if (sixel_beside_) x_ = std::min(end, text_end() - 1);
}

void Terminal::forget_tiles() {
  const auto clear = [](Line &line) {
    for (Cell &cell : line.cells)
      if (cell.ch >= kTiles) cell.ch = 0;
  };
  for (std::size_t i = 0; i < lines_.size(); ++i) clear(lines_[i]);
  for (Line &line : other_) clear(line);
  tilings_.clear();
  tile_bytes_ = 0;
  next_tile_ = kTiles;
}

// --- kitty

void Terminal::graphics(std::string_view text) {
  const std::size_t semicolon = std::min(text.find(';'), text.size());
  const std::string_view keys = text.substr(0, semicolon);
  const std::string_view data = text.substr(std::min(semicolon + 1, text.size()));
  const bool more = parse(keys).number('m') == 1;
  if (unread_) {
    if (unread_->second.size() + data.size() <= kMostUnread) unread_->second += data;
    if (more) return;
    const auto [first_keys, all] = *std::exchange(unread_, std::nullopt);
    return graphics_command(first_keys, all);
  }
  if (more) unread_.emplace(keys, data);
  else graphics_command(keys, data);
}

void Terminal::graphics_command(std::string_view keys, std::string_view data) {
  const Command command = parse(keys);
  std::uint32_t id = command.number('i');
  const std::uint32_t number = command.number('I'), quiet = command.number('q');
  const char action = command.letter('a', 't');
  const auto answer = [&](std::string_view what) {
    if ((id == 0 && number == 0) || quiet >= 2 || (quiet == 1 && what == "OK")) return;
    reply_ += "\x1b_Gi=" + std::to_string(id);
    if (number) reply_ += ",I=" + std::to_string(number);
    if (command.number('p')) reply_ += ",p=" + std::to_string(command.number('p'));
    reply_ += ";" + std::string(what) + "\x1b\\";
  };
  if (action == 'd') return delete_images(keys);
  if (action != 't' && action != 'T' && action != 'q' && action != 'p') return answer("ENOTSUP:no animations here");
  if (action == 'p') {
    if (id == 0 && number != 0)
      for (const auto &[known, stored] : images_)
        if (stored.number == number) id = std::max(id, known);  // the newest of that number
    const auto found = images_.find(id);
    if (found == images_.end()) return answer("ENOENT:no such image");
    place_image(id, found->second.image, keys);
    return answer("OK");
  }

  // Only what comes this way: files of this computer are nothing for a program that may be on another.
  if (command.letter('t', 'd') != 'd') return answer("EINVAL:only direct transmission");
  const std::uint32_t format = command.number('f') ? command.number('f') : 32;
  const int width = command.small('s'), height = command.small('v');
  std::string bytes = from_base64(data);
  if (command.letter('o', 0) == 'z') {
    // How long a PNG is doesn't follow from anything, and it is packed already.
    if (format == 100 || !good_size(width, height)) return answer("EINVAL:cannot be unpacked");
    auto plain = inflated(bytes, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * (format == 24 ? 3 : 4));
    if (!plain) return answer("EINVAL:cannot be unpacked");
    bytes = std::move(*plain);
  }
  ImagePtr image;
  if (format == 100) image = decode_png(bytes);
  else if (format == 24 || format == 32) image = image_of(bytes, width, height, format == 32);
  if (!image) return answer("EINVAL:not an image");
  if (action == 'q') return answer("OK");

  if (id == 0) {
    if (next_id_ < kOwnIds) next_id_ = kOwnIds;
    id = next_id_++;
  }
  forget_image(id);
  image_bytes_ += image->pixels.size();
  images_[id] = {image, number, ++image_age_};
  while (image_bytes_ > kMostBytes && images_.size() > 1)
    forget_image(std::ranges::min_element(images_, {}, [](const auto &one) { return one.second.age; })->first);
  if (action == 'T') place_image(id, image, keys);
  if (command.number('i') || number) answer("OK");
}

void Terminal::forget_image(std::uint32_t id) {
  const auto found = images_.find(id);
  if (found == images_.end()) return;
  image_bytes_ -= found->second.image->pixels.size();
  images_.erase(found);
  for (auto &list : placements_) std::erase_if(list, [id](const Placement &p) { return p.image_id == id; });
}

int Terminal::row_of(const Placement &placement) const {
  return static_cast<int>(placement.line - (alternate_ ? 0 : screen_line()));
}

void Terminal::place_image(std::uint32_t id, const ImagePtr &image, std::string_view keys) {
  const Command command = parse(keys);
  Shown shown{.image = image, .depth = command.depth};
  shown.from_x = std::min(command.small('x'), image->width - 1);
  shown.from_y = std::min(command.small('y'), image->height - 1);
  shown.from_width = image->width - shown.from_x;
  shown.from_height = image->height - shown.from_y;
  if (command.small('w')) shown.from_width = std::min<double>(shown.from_width, command.small('w'));
  if (command.small('h')) shown.from_height = std::min<double>(shown.from_height, command.small('h'));
  const int columns = std::min(command.small('c'), kMostLetters), rows = std::min(command.small('r'), kMostLetters);
  shown.x = static_cast<double>(std::min(command.small('X'), letter_width_ - 1)) / letter_width_;
  shown.y = static_cast<double>(std::min(command.small('Y'), letter_height_ - 1)) / letter_height_;
  shown.width = shown.from_width / letter_width_;
  shown.height = shown.from_height / letter_height_;
  if (columns && rows) {
    shown.width = columns;
    shown.height = rows;
  } else if (columns) {
    shown.height *= columns / shown.width;
    shown.width = columns;
  } else if (rows) {
    shown.width *= rows / shown.height;
    shown.height = rows;
  }
  // A bit less, so that rounding doesn't take one more letter.
  constexpr double kRounding = 1e-6;
  const auto covered = [](double length) {
    return std::clamp(static_cast<int>(std::ceil(std::min(length, 1.0 * kMostLetters) - kRounding)), 1, kMostLetters);
  };
  const Placement placement{.image_id = id, .id = command.number('p'),
                            .line = (alternate_ ? 0 : screen_line()) + y_, .column = x_,
                            .columns = columns ? columns : covered(shown.x + shown.width),
                            .rows = rows ? rows : covered(shown.y + shown.height), .shown = shown};
  std::vector<Placement> &list = placements_[alternate_];
  if (placement.id != 0)
    std::erase_if(list, [&](const Placement &p) { return p.image_id == id && p.id == placement.id; });
  std::erase_if(list, [this](const Placement &p) { return !alternate_ && p.line + p.rows <= dropped_; });
  if (list.size() >= kMostPlacements) list.erase(list.begin());
  list.push_back(placement);
  if (command.number('C') == 1) return;
  pending_wrap_ = false;
  for (int i = 1; i < placement.rows; ++i) line_feed();
  x_ = std::min(x_ + placement.columns, text_end() - 1);
}

void Terminal::delete_images(std::string_view keys) {
  const Command command = parse(keys);
  const char what = command.letter('d', 'a');
  const bool also_data = what >= 'A' && what <= 'Z';
  const int column = command.small('x') - 1, row = command.small('y') - 1;
  const auto covers = [this](const Placement &p, int x, int y) {
    const int top = row_of(p);
    return (x < 0 || (x >= p.column && x < p.column + p.columns)) && (y < 0 || (y >= top && y < top + p.rows));
  };
  const auto wanted = [&](const Placement &p) {
    switch (also_data ? static_cast<char>(what - 'A' + 'a') : what) {
      case 'a': return row_of(p) + p.rows > 0 && row_of(p) < rows_;
      case 'i': return p.image_id == command.number('i') && (!command.number('p') || p.id == command.number('p'));
      case 'n': {
        const auto found = images_.find(p.image_id);
        return found != images_.end() && found->second.number == command.number('I');
      }
      case 'c': return covers(p, x_, y_);
      case 'p': return column >= 0 && row >= 0 && covers(p, column, row);
      case 'q': return column >= 0 && row >= 0 && covers(p, column, row) && p.shown.depth == command.depth;
      case 'x': return column >= 0 && covers(p, column, -1);
      case 'y': return row >= 0 && covers(p, -1, row);
      case 'z': return p.shown.depth == command.depth;
      case 'r': return p.image_id >= command.number('x') && p.image_id <= command.number('y');
      default: return false;
    }
  };
  std::vector<std::uint32_t> gone;
  std::erase_if(placements_[alternate_], [&](const Placement &p) {
    if (!wanted(p)) return false;
    gone.push_back(p.image_id);
    return true;
  });
  if (!also_data) return;
  if (what == 'I') gone.push_back(command.number('i'));  // it may be shown nowhere
  for (const std::uint32_t id : gone) {
    const auto shows = [id](const Placement &p) { return p.image_id == id; };
    if (std::ranges::none_of(placements_[0], shows) && std::ranges::none_of(placements_[1], shows)) forget_image(id);
  }
}

// The text of these rows went up (or down, below 0), and what is on it too.
void Terminal::move_images(int top, int bottom, int count) {
  std::erase_if(placements_[alternate_], [&](Placement &p) {
    const int row = row_of(p);
    if (row + p.rows <= top || row > bottom || (row < top && top > 0)) return false;
    p.line -= count;
    return row - count + p.rows <= top || row - count > bottom;
  });
}

void Terminal::collect_images(int first, Frame &frame) const {
  frame.images.clear();
  for (int y = 0; y < rows_ && !tilings_.empty(); ++y)
    for (int x = 0; x < columns_;) {
      const auto ch = [&](int column) { return frame.cells[static_cast<std::size_t>(y * columns_ + column)].ch; };
      const char32_t piece = ch(x);
      const int start = x++;
      if (piece < kTiles) continue;
      const auto after = std::ranges::upper_bound(tilings_, piece, {}, &Tiling::first);
      if (after == tilings_.begin()) continue;
      const Tiling &tiling = *(after - 1);
      const auto index = piece - tiling.first;
      if (index >= static_cast<char32_t>(tiling.columns * tiling.rows)) continue;
      const int row = static_cast<int>(index) / tiling.columns, column = static_cast<int>(index) % tiling.columns;
      // Pieces that follow each other are one part.
      while (x < columns_ && column + x - start < tiling.columns && ch(x) == piece + static_cast<char32_t>(x - start)) ++x;
      const Image &image = *tiling.image;
      const int from_x = column * tiling.piece_width, from_y = row * tiling.piece_height;
      const int width = std::min((x - start) * tiling.piece_width, image.width - from_x);
      const int height = std::min(tiling.piece_height, image.height - from_y);
      if (width <= 0 || height <= 0) continue;
      frame.images.push_back({.image = tiling.image, .from_x = 1.0 * from_x, .from_y = 1.0 * from_y,
                              .from_width = 1.0 * width, .from_height = 1.0 * height, .x = 1.0 * start, .y = 1.0 * y,
                              .width = 1.0 * width / tiling.piece_width, .height = 1.0 * height / tiling.piece_height,
                              .depth = -1});
    }
  const std::int64_t top = alternate_ ? 0 : dropped_ + first;
  for (const Placement &p : placements_[alternate_]) {
    if (p.line + p.rows <= top || p.line >= top + rows_) continue;
    Shown shown = p.shown;
    shown.x += p.column;
    shown.y += static_cast<double>(p.line - top);
    frame.images.push_back(std::move(shown));
  }
  std::ranges::stable_sort(frame.images, {}, &Shown::depth);
}

}  // namespace nexo::vt
