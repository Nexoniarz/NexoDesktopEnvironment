// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The part of the window with the terminal: it draws the session that is
// shown, and takes the keyboard and the mouse for it.
#pragma once

#include <NTK/N_Group.H>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "font.hpp"
#include "vt/images.hpp"
#include "keys.hpp"
#include "painters.hpp"
#include "picture.hpp"
#include "session.hpp"

class N_Window;

namespace nexo {

class Screen : public N_Group {
 public:
  struct Host {
    std::function<bool()> shortcut;                       // a key of the window; true if it was one
    std::function<void(const std::string &link)> menu;    // the right button
    std::function<void(const std::string &link)> open;
    std::function<void(Screen *)> focused;                // it got the keyboard
    std::function<bool(const std::string &text)> may_paste;
  };
  Screen(int x, int y, int w, int h, const Options &options, Host host);
  ~Screen() override;

  void show_session(Session *session);  // which has to live until another is shown
  void options_changed();
  void set_behind(vt::ImagePtr picture);  // nothing: the ground has a colour
  void set_aside(bool aside);             // the keyboard is in another terminal of the tab
  void flash();
  Session *session() const { return session_; }
  bool has_gl() const { return can_gl_; }
  void news();                          // the session has something new
  Child::Size size() const { return size_; }
  // The size of a window part with this many places.
  void natural_size(int columns, int rows, int &w, int &h) const;

  bool has_selection() const { return selection_.has_value(); }
  void copy();
  void paste(bool clipboard);
  void select_all();
  void scroll_to(int lines);                    // above the end
  void scroll_by(int lines) { scroll_to(scrolled_ + lines); }
  // From the last place found, or from the end.
  bool find(const std::string &text, bool backwards, bool anew);
  void take_keyboard();

  void resize(int x, int y, int w, int h) override;
  void settle();  // the size is the last one for now
  int event(int event);  // for the window that is drawn on
  void paint_gl();
  void forget_gl() { painter_.reset(); }
  void paint_plain();

 private:
  enum class Unit { Letter, Word, Line };

  double scale() const;
  void make_font();
  void make_surface(bool with_gl);
  void fit();                       // the session gets the size there is
  void fit_soon();                  // when it no longer changes: each size makes a shell write its prompt anew
  bool prepare();                   // the picture for a frame; false if there is nothing to draw
  void redraw_soon();
  static void on_redraw(void *self);
  static void on_blink(void *self);
  static void on_drag(void *self);
  static void on_plain(void *self);
  static void on_flash(void *self);
  static void on_fit(void *self);
  bool shown_once_ = false;
  void hide_pointer(bool hide);
  void restart_blinking();
  void show_bar();
  static void on_bar(void *self);

  int key();
  int push();
  int drag();
  int release();
  int wheel();
  int move();
  void type(const std::string &bytes);
  bool tell_mouse(MouseEvent event, int button);
  vt::Place place_at_pointer(bool between = false) const;
  void extend_selection();
  void hover();
  // An address, or the whole path of a file whose name is there; empty for neither.
  std::string link_at(vt::Place at, vt::Place *from = nullptr, vt::Place *to = nullptr) const;
  void pixel_at_pointer(int &x, int &y) const;

  const Options &options_;
  Host host_;
  std::unique_ptr<Font> font_;
  std::unique_ptr<GlPainter> painter_;
  N_Window *surface_ = nullptr;
  bool gl_ = false;
  Session *session_ = nullptr;
  Child::Size size_;

  vt::Frame frame_;
  vt::Palette palette_;
  Picture picture_;
  vt::ImagePtr behind_;
  bool aside_ = false, blinking_on_ = true, pointer_hidden_ = false, with_alpha_ = false;
  double flash_ = 0;
  bool can_gl_ = false;
  std::vector<unsigned char> pixels_;
  std::chrono::steady_clock::time_point drawn_{}, held_since_{};
  bool held_ = false;

  int scrolled_ = 0;
  std::int64_t screen_line_ = 0;  // the first of the screen when it was last drawn
  double wheel_rest_ = 0;
  std::optional<Selection> selection_;
  vt::Place anchor_, anchor_end_;
  Unit unit_ = Unit::Letter;
  bool selecting_ = false, moving_bar_ = false, cursor_on_ = true, focused_ = false;
  int blinks_ = 0;
  int bar_offset_ = 0, pressed_ = kNoButton;
  vt::Place told_{-1, -1};  // the last place a program heard of
  double bar_ = 0;
  std::string link_;
  std::optional<std::pair<vt::Place, vt::Place>> link_place_;
};

}  // namespace nexo
