// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A terminal without a window: it takes what programs write and keeps what is
// to be seen. It follows xterm, with what programs of today expect besides.
//
// Not safe to be used by several threads at once; the owner has a lock.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cell.hpp"
#include "images.hpp"

namespace nexo::vt {

enum class CursorForm { Block, Underline, Bar };
enum class MouseMode { Off, Press, Click, Drag, Move };         // modes 9, 1000, 1002, 1003
enum class MouseFormat { Old, Utf8, Sgr };                      // and 1005, 1006

// A place in the text. Lines are numbered from the first one there ever was,
// so a place stays the same while the text scrolls.
struct Place {
  std::int64_t line = 0;
  int column = 0;
  auto operator<=>(const Place &) const = default;
};

// What a window needs to show the terminal: a copy, so drawing holds up nobody.
struct Frame {
  int columns = 0, rows = 0;
  std::int64_t first_line = 0;  // the number of the topmost one
  std::vector<Cell> cells;
  std::unordered_map<char32_t, std::u32string> clusters;  // those that are in the cells
  int cursor_x = 0, cursor_y = 0;                         // y is outside when it is scrolled away
  bool cursor_visible = true, cursor_blinks = false, reversed = false;
  CursorForm cursor = CursorForm::Block;
  int history = 0;  // lines above the screen
  std::vector<Shown> images;  // those below the letters first
};

// The colours that programs ask for, and may change.
struct Palette {
  std::array<std::uint32_t, 256> colours{};
  std::uint32_t text = 0, ground = 0, cursor = 0;
};

// What the user decides about programs.
struct Habits {
  bool ambiguous_wide = false;
  bool join_emoji = true;  // of several characters, as programs of today expect
  bool links = true, images = true;
  bool clipboard = true;   // they may put something there; reading it is never allowed
  std::u32string word_ends = U" \t\"'`()[]{}<>|;,│";
};

class Terminal {
 public:
  Terminal(int columns, int rows, int history);

  void write(std::string_view bytes);
  // `at_prompt`: a shell waits for a command. It writes its lines anew for the
  // new size, from where they began; wrapped they would begin elsewhere, and
  // leave pieces behind each time.
  void resize(int columns, int rows, bool at_prompt = false);
  void set_letter_size(int width, int height);  // in pixels, for images
  void set_habits(const Habits &habits);
  // What has to be sent to the program: answers to its questions.
  std::string take_reply() { return std::exchange(reply_, {}); }

  int columns() const { return columns_; }
  int rows() const { return rows_; }
  int history() const { return alternate_ ? 0 : static_cast<int>(lines_.size()) - rows_; }
  std::int64_t first_line() const { return dropped_; }  // the oldest there still is
  std::int64_t screen_line() const { return alternate_ ? dropped_ : dropped_ + history(); }
  void clear_history();

  // `scrolled`: how many lines the window is above the end.
  void copy_view(int scrolled, Frame &frame) const;
  // Without spaces at the ends of lines; lines that only wrapped are one.
  std::string text(Place from, Place to, bool block = false) const;
  // The word or address around a place; from is after to if there is none.
  std::pair<Place, Place> word_at(Place at) const;
  std::pair<Place, Place> line_at(Place at) const;
  // An address such as "https://…" at that place, or "".
  std::string link_at(Place at, Place *from = nullptr, Place *to = nullptr) const;
  // What around that place could be the name of a file, the longest first: names may have
  // spaces, and "file.c:12:" is one with a line after it. Only the disk knows which is one.
  struct Name {
    std::string text;
    Place from, to;
  };
  std::vector<Name> names_at(Place at) const;
  // The next place of the text, without regard to case.
  std::optional<std::pair<Place, Place>> find(std::u32string_view wanted, Place from, bool backwards) const;

  const std::string &title() const { return title_; }
  const std::string &folder() const { return folder_; }  // as the shell tells with OSC 7
  // Lets programs read the screen (DECRQCRA). For tests of terminals only: what
  // is shown may not be meant for the program that is asking.
  void allow_reading() { may_read_ = true; }
  bool sound() const;  // for tests: what is kept about the lines is true
  bool take_bell() { return std::exchange(bell_, false); }
  struct Copied {
    std::string text;
    bool primary = false;  // for the middle button
  };
  std::optional<Copied> take_copied() { return std::exchange(copied_, std::nullopt); }
  void start_again() {  // as "reset" does, for when a program left a mess
    reset();
    clear_history();
  }

  void set_palette(const Palette &palette);  // the user's, which programs may change until a reset
  const Palette &palette() const { return palette_; }
  unsigned palette_changes() const { return palette_changes_; }

  bool alternate() const { return alternate_; }
  bool cursor_keys() const { return cursor_keys_; }
  bool bracketed_paste() const { return bracketed_paste_; }
  bool focus_events() const { return focus_events_; }
  bool wheel_as_keys() const { return wheel_as_keys_; }
  bool held_back() const { return held_back_; }  // the program is in the middle of a picture
  void show_anyway() { held_back_ = false; }
  MouseMode mouse() const { return mouse_; }
  MouseFormat mouse_format() const { return mouse_format_; }

 private:
  struct Pen {
    Colour fg = kDefaultColour, bg = kDefaultColour;
    std::uint16_t attributes = 0;
    std::uint16_t link = 0;
  };
  struct Saved {
    int x = 0, y = 0;
    Pen pen;
    bool origin = false, pending_wrap = false;
    std::array<bool, 2> graphics{};
    int charset = 0;
  };
  enum class State { Ground, Escape, EscapeMore, Csi, CsiMore, CsiIgnore, String, StringEnd };

  // The parser.
  void ascii(const char *text, std::size_t count);
  std::size_t utf8(std::string_view bytes);
  void step(unsigned char byte);
  void control(unsigned char byte);
  void escape(unsigned char byte);
  void parameter(unsigned char byte);
  void csi(unsigned char byte);
  void end_string();
  int number(std::size_t i, int otherwise) const;

  // What the sequences do.
  void put(char32_t c);
  void combine(char32_t c);
  bool joins(char32_t c) const;
  int last_letter() const;  // its column; -1: none
  std::u32string letter_text(const Cell &cell) const;
  void widen(int x);
  void link_command(std::string_view text);
  void copy_command(std::string_view text);
  void report_graphics();

  // Images, in images.cpp.
  void show_sixel(std::string_view data);
  void forget_tiles();
  void graphics(std::string_view text);
  void graphics_command(std::string_view keys, std::string_view data);
  void place_image(std::uint32_t id, const ImagePtr &image, std::string_view keys);
  void delete_images(std::string_view keys);
  void forget_image(std::uint32_t id);
  void move_images(int top, int bottom, int count);
  int row_of(const Placement &placement) const;
  void collect_images(int first, Frame &frame) const;
  void style();
  Colour read_colour(std::size_t &i) const;
  void set_mode(int mode, bool on);
  int mode_state(int mode) const;
  void report_mode(int mode, bool own);
  void set_alternate(bool on, bool clear);
  void colour_command(int command, std::string_view text);
  void window_command();
  void report_checksum();
  void report_setting(std::string_view which);
  void report_state(int what);
  static std::string style_text(const Pen &pen);
  void report_style();
  struct Rectangle {
    int top, left, bottom, right;  // all belong to it
  };
  std::optional<Rectangle> rectangle(std::size_t first) const;  // from the numbers that begin there
  void rectangle_command(unsigned char byte);
  void other_command(unsigned char byte);  // with something between the numbers and the letter
  void reset();
  void soft_reset();

  // The screen.
  Line &row(int y);                   // to be changed anywhere
  Line &row_to(int y, int end);       // to be changed before `end` only
  const Line &line(int index) const;  // from the oldest one
  int line_count() const { return alternate_ ? rows_ : static_cast<int>(lines_.size()); }
  Cell blank() const { return {.ch = 0, .fg = kDefaultColour, .bg = pen_.bg, .attributes = 0}; }
  void split_wide(Line &line, int x);
  void erase(int y, int from, int to, bool keep = false);  // `keep` what is protected
  void erase_rows(int from, int to, bool keep = false);
  void line_feed();
  void wrap_line();
  void move_back(int count);
  void scroll_up(int top, int bottom, int count, bool into_history = true);
  void shift_part(int top, int bottom, int count);       // between the side margins; below 0: down
  void shift_columns(int x, int top, int bottom, int count);  // up to the right margin; below 0: left
  bool narrow() const { return left_ > 0 || right_ < columns_ - 1; }
  bool between_sides() const { return x_ >= left_ && x_ <= right_; }
  int text_start() const { return x_ >= left_ ? left_ : 0; }
  int text_end() const { return (x_ <= right_ ? right_ : columns_ - 1) + 1; }
  void clear_margins();
  void scroll_down(int top, int bottom, int count);
  void move_to(int x, int y);
  void next_tab(int count);
  void save_cursor();
  void restore_cursor();
  void reflow(int columns, int rows, bool at_prompt);

  // Lines that come and go only at the ends, without moving the others.
  class Ring {
   public:
    std::size_t size() const { return count_; }
    Line &operator[](std::size_t i) { return lines_[place(i)]; }
    const Line &operator[](std::size_t i) const { return lines_[place(i)]; }
    void reset(std::size_t capacity);
    bool full() const { return count_ == lines_.size(); }
    Line &grow();       // a line at the end; what it had before may still be in it
    void drop_first() { first_ = place(1); --count_; }
    void drop_last() { --count_; }

   private:
    std::size_t place(std::size_t i) const {  // a division would be slower
      const std::size_t at = first_ + i;
      return at < lines_.size() ? at : at - lines_.size();
    }

    std::vector<Line> lines_;
    std::size_t first_ = 0, count_ = 0;
  };

  int columns_, rows_, history_;
  Ring lines_;                   // the history, and after it the screen
  std::vector<Line> other_;      // the alternate screen
  std::int64_t dropped_ = 0;
  std::int64_t prompt_ = -1;     // the line where the shell says that its prompt begins (OSC 133)
  std::vector<bool> tabs_;
  std::vector<std::u32string> clusters_;
  std::unordered_map<std::u32string, char32_t> cluster_numbers_;

  int x_ = 0, y_ = 0;
  int top_ = 0, bottom_ = 0, left_ = 0, right_ = 0;  // the region that scrolls; all belong to it
  bool pending_wrap_ = false;  // the last column is written, and the next letter goes below
  Pen pen_;
  Saved saved_, saved_other_;
  std::array<bool, 2> graphics_{};  // G0 and G1 are DEC's line drawings
  int charset_ = 0;
  char32_t last_ = 0;  // for REP
  int after_x_ = -1, after_y_ = -1;  // where the cursor was after the last letter

  bool tab_wraps_ = false;     // mode 41: a tab after a full line goes to the next one
  bool side_margins_ = false, reverse_wrap_ = false, reverse_wrap_further_ = false;  // modes 69, 45, 1045
  enum class Protection { Off, Iso, Dec } protection_ = Protection::Off;  // who asked last
  std::unordered_map<int, bool> saved_modes_;
  bool alternate_ = false, origin_ = false, wrap_ = true, insert_ = false, new_line_ = false;
  bool cursor_visible_ = true, cursor_blinks_ = false, cursor_keys_ = false, reversed_ = false;
  bool bracketed_paste_ = false, focus_events_ = false, wheel_as_keys_ = true, held_back_ = false;
  CursorForm cursor_ = CursorForm::Block;
  MouseMode mouse_ = MouseMode::Off;
  MouseFormat mouse_format_ = MouseFormat::Old;

  State state_ = State::Ground;
  std::array<int, 32> numbers_{};   // -1: left out
  std::uint32_t joined_ = 0;        // a bit for each that came after ":" and not ";"
  std::size_t count_ = 0;
  char marker_ = 0, middle_ = 0;    // "?" and the like before the numbers, " " after them
  char string_kind_ = 0;
  std::string string_;
  char32_t code_ = 0;  // a character of which more bytes have to come
  int code_left_ = 0;
  char32_t code_least_ = 0;

  Habits habits_;
  bool joins_ = true;  // mode 2027
  std::vector<std::string> links_;  // the number of the first is 1
  std::unordered_map<std::string, std::uint16_t> link_numbers_;
  std::optional<Copied> copied_;

  int letter_width_ = 8, letter_height_ = 16;
  bool sixel_still_ = false, sixel_beside_ = false;  // modes 80 and 8452
  std::vector<Tiling> tilings_;                      // by their first number
  char32_t next_tile_ = kTiles;
  std::size_t tile_bytes_ = 0;
  struct Stored {
    ImagePtr image;
    std::uint32_t number = 0;
    std::uint64_t age = 0;
  };
  std::unordered_map<std::uint32_t, Stored> images_;
  std::size_t image_bytes_ = 0;
  std::uint64_t image_age_ = 0;
  std::uint32_t next_id_ = 0;
  std::array<std::vector<Placement>, 2> placements_;            // of the main and the alternate screen
  std::optional<std::pair<std::string, std::string>> unread_;  // the keys and the data so far

  std::string reply_, title_, folder_;
  std::vector<std::string> titles_;
  bool bell_ = false, may_read_ = false;
  Palette palette_, user_palette_;
  unsigned palette_changes_ = 0;
};

}  // namespace nexo::vt
