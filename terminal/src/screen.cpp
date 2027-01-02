// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <epoxy/gl.h>  // before anything that has OpenGL's own header

#include "screen.hpp"

#include <NTK/N_Gl_Window.H>
#include <NTK/N_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <tuple>

namespace nexo {

namespace {

constexpr int kMargin = 8, kBarWidth = 12;  // in the toolkit's units
constexpr double kFrame = 1.0 / 120;        // no more pictures than this can be seen
constexpr double kBlink = 0.55, kBarStays = 1.0, kLongestHold = 0.15, kDragStep = 0.05;
constexpr int kBlinks = 20;                 // then it stays, so nothing runs for nobody
constexpr int kWheelLines = 3;

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point then) { return std::chrono::duration<double>(Clock::now() - then).count(); }

class GlSurface : public N_Gl_Window {
 public:
  GlSurface(Screen &screen, int x, int y, int w, int h, bool alpha)
      : N_Gl_Window(x, y, w, h), screen_(screen) {
    mode(NTK_RGB | NTK_DOUBLE | NTK_OPENGL3 | (alpha ? NTK_ALPHA : 0));
    end();
  }
  ~GlSurface() override { GlSurface::hide(); }
  void hide() override {
    // What was made in the context goes before it does.
    if (shown()) {
      make_current();
      screen_.forget_gl();
    }
    N_Gl_Window::hide();
  }
  void draw() override { screen_.paint_gl(); }
  int handle(int event) override {
    const int used = screen_.event(event);
    return used ? used : N_Gl_Window::handle(event);
  }

 private:
  Screen &screen_;
};

class PlainSurface : public N_Window {
 public:
  PlainSurface(Screen &screen, int x, int y, int w, int h) : N_Window(x, y, w, h), screen_(screen) {
    box(NTK_NO_BOX);
    end();
  }
  void draw() override { screen_.paint_plain(); }
  int handle(int event) override {
    const int used = screen_.event(event);
    return used ? used : N_Window::handle(event);
  }

 private:
  Screen &screen_;
};

bool wants_gl() {
  const char *way = std::getenv("NEXO_TERMINAL_RENDERER");
  return !way || std::strcmp(way, "software") != 0;
}

Held held_keys() {
  return {.shift = Ntk::event_shift() != 0, .alt = Ntk::event_alt() != 0, .control = Ntk::event_ctrl() != 0};
}

std::uint32_t rgb_of(N_Color colour) {
  uchar r = 0, g = 0, b = 0;
  Ntk::get_color(colour, r, g, b);
  return static_cast<std::uint32_t>(r) << 16 | static_cast<std::uint32_t>(g) << 8 | b;
}

}  // namespace

Screen::Screen(int x, int y, int w, int h, const Options &options, Host host)
    : N_Group(x, y, w, h), options_(options), host_(std::move(host)) {
  box(NTK_NO_BOX);
  make_font();
  can_gl_ = wants_gl() && N_Gl_Window::can_do(NTK_RGB | NTK_DOUBLE | NTK_OPENGL3);
  if (wants_gl() && !can_gl_) std::fputs("nexo-terminal: drawing without OpenGL: the X server has none that fits\n", stderr);
  make_surface(can_gl_);
  end();
  resizable(nullptr);
  fit();
}

Screen::~Screen() {
  for (const N_Timeout_Handler handler : {on_redraw, on_blink, on_drag, on_plain, on_bar, on_flash, on_fit}) Ntk::remove_timeout(handler, this);
  delete surface_;  // while there still is a painter to be put away
}

double Screen::scale() const {
  N_Window *top = window();
  return Ntk::screen_scale(top ? top->screen_num() : 0);
}

void Screen::make_font() {
  constexpr double kDotsPerPoint = 96.0 / 72;
  constexpr double kPercent = 100;
  font_ = std::make_unique<Font>(FontChoice{.family = options_.font,
                                            .pixels = options_.font_size * kDotsPerPoint * scale(),
                                            .wide = options_.letter_width / kPercent,
                                            .high = options_.letter_height / kPercent, .bold = options_.bold});
  if (painter_) painter_->forget_atlas();
}

void Screen::make_surface(bool with_gl) {
  const bool shown = surface_ && surface_->shown(), focus = surface_ && Ntk::focus() == surface_;
  delete surface_;
  begin();
  gl_ = with_gl;
  with_alpha_ = options_.ground == Ground::SeeThrough;
  if (with_gl) surface_ = new GlSurface(*this, x(), y(), w(), h(), with_alpha_);
  else surface_ = new PlainSurface(*this, x(), y(), w(), h());
  end();
  resizable(nullptr);
  if (shown) surface_->show();
  if (focus) surface_->take_focus();
}

void Screen::on_plain(void *self) {
  auto *screen = static_cast<Screen *>(self);
  screen->can_gl_ = false;
  screen->make_surface(false);
}

void Screen::natural_size(int columns, int rows, int &w, int &h) const {
  const double s = scale();
  w = static_cast<int>(std::ceil(columns * font_->cell_width() / s)) + 2 * kMargin;
  h = static_cast<int>(std::ceil(rows * font_->cell_height() / s)) + 2 * kMargin;
}

void Screen::fit() {
  const double s = scale();
  const int margin = static_cast<int>(kMargin * s);
  const int width = static_cast<int>(w() * s) - 2 * margin, height = static_cast<int>(h() * s) - 2 * margin;
  const Child::Size now{.columns = std::max(width / font_->cell_width(), 2),
                        .rows = std::max(height / font_->cell_height(), 1),
                        .width = std::max(width / font_->cell_width(), 2) * font_->cell_width(),
                        .height = std::max(height / font_->cell_height(), 1) * font_->cell_height()};
  const bool other = now.columns != size_.columns || now.rows != size_.rows || now.width != size_.width ||
                     now.height != size_.height;
  size_ = now;
  if (!session_) return;
  int columns = 0, rows = 0;
  {
    const Session::Hold terminal = session_->hold();
    columns = terminal->columns();
    rows = terminal->rows();
    terminal->set_letter_size(font_->cell_width(), font_->cell_height());
  }
  if (other || columns != now.columns || rows != now.rows) {
    selection_.reset();
    link_place_.reset();
    link_.clear();
    session_->resize(now);
  }
  redraw_soon();
}

void Screen::fit_soon() {
  if (!session_ || !shown_once_) return fit();
  constexpr double kStill = 0.06;
  Ntk::remove_timeout(on_fit, this);
  Ntk::add_timeout(kStill, on_fit, this);
  redraw_soon();
}

void Screen::settle() {
  if (!Ntk::has_timeout(on_fit, this)) return;
  Ntk::remove_timeout(on_fit, this);
  fit();
}

void Screen::on_fit(void *self) { static_cast<Screen *>(self)->fit(); }

void Screen::resize(int x, int y, int w, int h) {
  N_Group::resize(x, y, w, h);
  if (!surface_) return;
  surface_->resize(x, y, w, h);
  fit_soon();
}

void Screen::show_session(Session *session) {
  session_ = session;
  selection_.reset();
  link_place_.reset();
  link_.clear();
  scrolled_ = 0;
  held_ = false;
  if (!session) return;
  screen_line_ = session->hold()->screen_line();
  shown_once_ = false;  // its first size comes at once
  fit();
  shown_once_ = true;
  restart_blinking();
}

void Screen::set_behind(vt::ImagePtr picture) {
  behind_ = std::move(picture);
  redraw_soon();
}

void Screen::set_aside(bool aside) {
  if (aside == aside_) return;
  aside_ = aside;
  redraw_soon();
}

void Screen::flash() {
  constexpr double kStrength = 0.25, kLength = 0.12;
  flash_ = kStrength;
  Ntk::remove_timeout(on_flash, this);
  Ntk::add_timeout(kLength, on_flash, this);
  redraw_soon();
}

void Screen::on_flash(void *self) {
  static_cast<Screen *>(self)->flash_ = 0;
  static_cast<Screen *>(self)->redraw_soon();
}

void Screen::options_changed() {
  make_font();
  if (gl_ && with_alpha_ != (options_.ground == Ground::SeeThrough)) make_surface(true);
  if (options_.scroll_bar != ScrollBar::Sometimes) bar_ = 0;
  fit();
  restart_blinking();
}

void Screen::take_keyboard() { surface_->take_focus(); }

// --- pictures

void Screen::news() {
  if (!session_) return;
  if (options_.cursor_blinks && cursor_on_ == false) restart_blinking();
  if (options_.scroll_on_output) scrolled_ = 0;
  redraw_soon();
}

// At once if the last picture was some time ago: what is typed is seen without a delay.
void Screen::redraw_soon() {
  if (Ntk::has_timeout(on_redraw, this)) return;
  const double wait = kFrame - seconds_since(drawn_);
  if (wait <= 0) surface_->redraw();
  else Ntk::add_timeout(wait, on_redraw, this);
}

void Screen::on_redraw(void *self) { static_cast<Screen *>(self)->surface_->redraw(); }

bool Screen::prepare() {
  drawn_ = Clock::now();
  const double s = scale();
  const auto pixels = [s](int units) { return static_cast<int>(std::lround(units * s)); };
  if (session_) {
    const Session::Hold terminal = session_->hold();
    // A program that says so is in the middle of something: the last picture stays.
    if (terminal->held_back()) {
      if (!held_) held_since_ = drawn_;
      held_ = true;
      if (seconds_since(held_since_) < kLongestHold && !frame_.cells.empty()) {
        Ntk::repeat_timeout(kFrame, on_redraw, this);
        if (frame_.columns == terminal->columns() && frame_.rows == terminal->rows()) return !picture_.quads.empty();
      } else {
        terminal->show_anyway();
        held_ = false;
      }
    } else {
      held_ = false;
    }
    // Who reads further up isn't moved by what comes below.
    const std::int64_t line = terminal->screen_line();
    if (scrolled_ > 0) scrolled_ += static_cast<int>(line - screen_line_);
    screen_line_ = line;
    scrolled_ = std::clamp(scrolled_, 0, terminal->history());
    terminal->copy_view(scrolled_, frame_);
    palette_ = terminal->palette();
  }
  if (!session_ || frame_.cells.empty()) return false;
  constexpr double kPercent = 100;
  const N_Window *top = surface_->top_window();
  const bool see_through = gl_ && with_alpha_ && top && top->translucent();
  const Look look{.width = pixels(w()), .height = pixels(h()), .margin = static_cast<int>(kMargin * s),
                  .focused = focused_, .cursor_on = cursor_on_,
                  .blinking_on = blinking_on_ || !options_.text_blinks, .ligatures = options_.ligatures,
                  .bright_bold = options_.bright_bold, .aside = aside_,
                  .opacity = behind_ || see_through ? options_.opacity / kPercent : 1, .flash = flash_, .behind = behind_,
                  .shape = frame_.cursor == vt::CursorForm::Block ? options_.cursor : frame_.cursor,
                  .selection = selection_, .link = link_place_,
                  .selected = [this] {
                    if (options_.selection) return *options_.selection;
                    const std::uint32_t accent = rgb_of(N_Relief::color(RELIEF_ACCENT)), ground = palette_.ground;
                    std::uint32_t out = 0;  // a third of the accent over the ground
                    for (const int shift : {0, 8, 16})
                      out |= ((accent >> shift & 0xffU) + 2 * (ground >> shift & 0xffU)) / 3 << shift;
                    return out;
                  }(),
                  .selected_text = options_.selection_text, .cursor_text = options_.cursor_text,
                  .bold_text = options_.bold_text,
                  .scrolled = scrolled_, .bar = options_.scroll_bar == ScrollBar::Shown ? 1 : bar_,
                  .bar_width = pixels(kBarWidth)};
  make_picture(frame_, palette_, look, *font_, picture_);
  if (picture_.blinks && options_.text_blinks && focused_ && !Ntk::has_timeout(on_blink, this))
    Ntk::add_timeout(kBlink, on_blink, this);
  return true;
}

void Screen::paint_gl() {
  auto &surface = static_cast<GlSurface &>(*surface_);
  if (!surface.context_valid()) {
    try {
      painter_ = std::make_unique<GlPainter>();
      surface.swap_interval(0);  // a window that nobody sees would wait for ever
    } catch (const std::runtime_error &error) {
      std::fprintf(stderr, "nexo-terminal: drawing without OpenGL: %s\n", error.what());
      Ntk::add_timeout(0, on_plain, this);  // not while it is drawing
      return;
    }
  }
  if (painter_ && prepare()) painter_->paint(picture_, *font_, surface.pixel_w(), surface.pixel_h());
}

void Screen::paint_plain() {
  if (!prepare()) return;
  const double s = scale();
  const int width = static_cast<int>(std::lround(w() * s)), height = static_cast<int>(std::lround(h() * s));
  paint_software(picture_, *font_, width, height, pixels_);
  N_RGB_Image image(pixels_.data(), width, height, 3);
  image.scale(w(), h(), 0, 1);
  image.draw(0, 0);
}

void Screen::restart_blinking() {
  cursor_on_ = blinking_on_ = true;
  blinks_ = 0;
  Ntk::remove_timeout(on_blink, this);
  if (focused_) Ntk::add_timeout(kBlink, on_blink, this);
  redraw_soon();
}

void Screen::on_blink(void *self) {
  auto *screen = static_cast<Screen *>(self);
  const bool cursor = (screen->options_.cursor_blinks || screen->frame_.cursor_blinks) && screen->blinks_ < kBlinks;
  const bool text = screen->picture_.blinks && screen->options_.text_blinks && screen->focused_;
  screen->cursor_on_ = !cursor || !screen->cursor_on_;
  screen->blinking_on_ = !text || !screen->blinking_on_;
  screen->surface_->redraw();
  if (cursor) ++screen->blinks_;
  if (cursor || text) Ntk::repeat_timeout(kBlink, on_blink, self);
}

void Screen::show_bar() {
  if (options_.scroll_bar != ScrollBar::Sometimes) return redraw_soon();
  bar_ = 1;
  Ntk::remove_timeout(on_bar, this);
  Ntk::add_timeout(kBarStays, on_bar, this);
  redraw_soon();
}

void Screen::on_bar(void *self) {
  auto *screen = static_cast<Screen *>(self);
  if (screen->moving_bar_ || screen->bar_ <= 0) return;
  screen->bar_ -= 0.2;
  screen->surface_->redraw();
  if (screen->bar_ > 0) Ntk::repeat_timeout(0.02, on_bar, self);
}

void Screen::scroll_to(int lines) {
  if (!session_) return;
  const int now = std::clamp(lines, 0, session_->hold()->history());
  if (now == scrolled_) return;
  scrolled_ = now;
  show_bar();
}

// --- the keyboard

void Screen::type(const std::string &bytes) {
  if (bytes.empty() || !session_) return;
  session_->send(bytes);
  if (options_.scroll_on_key) scrolled_ = 0;
  if (selection_) selection_.reset();
  restart_blinking();
}

int Screen::key() {
  if (host_.shortcut && host_.shortcut()) return 1;
  if (!session_) return 0;
  std::string bytes;
  {
    const Session::Hold terminal = session_->hold();
    bytes = key_bytes(Ntk::event_key(), {Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())},
                      held_keys(), *terminal, {options_.backspace, options_.delete_key});
  }
  if (bytes.empty()) return 0;
  hide_pointer(options_.hide_pointer);
  type(bytes);
  // Where an input method shows what it has so far.
  const double s = scale();
  n_set_spot(NTK_COURIER, options_.font_size,
             static_cast<int>(kMargin + frame_.cursor_x * font_->cell_width() / s),
             static_cast<int>(kMargin + (frame_.cursor_y + 1) * font_->cell_height() / s),
             static_cast<int>(font_->cell_width() / s), static_cast<int>(font_->cell_height() / s), surface_);
  return 1;
}

void Screen::hide_pointer(bool hide) {
  if (hide == pointer_hidden_) return;
  pointer_hidden_ = hide;
  surface_->cursor(hide ? NTK_CURSOR_NONE : NTK_CURSOR_INSERT);
}

void Screen::copy() {
  if (!selection_ || !session_) return;
  const std::string text = session_->hold()->text(selection_->from, selection_->to, selection_->block);
  if (!text.empty()) Ntk::copy(text.c_str(), static_cast<int>(text.size()), 1);
}

void Screen::paste(bool clipboard) { Ntk::paste(*surface_, clipboard ? 1 : 0); }

void Screen::select_all() {
  if (!session_) return;
  const Session::Hold terminal = session_->hold();
  selection_ = Selection{.from = {terminal->first_line(), 0},
                         .to = {terminal->screen_line() + terminal->rows() - 1, terminal->columns() - 1}};
  redraw_soon();
}

bool Screen::find(const std::string &text, bool backwards, bool anew) {
  if (!session_) return false;
  if (anew) selection_.reset();
  std::u32string wanted;
  for (std::size_t i = 0; i < text.size();) {
    int length = 1;
    wanted += static_cast<char32_t>(n_utf8decode(text.data() + i, text.data() + text.size(), &length));
    i += static_cast<std::size_t>(std::max(length, 1));
  }
  std::optional<std::pair<vt::Place, vt::Place>> found;
  int to = 0;
  {
    const Session::Hold terminal = session_->hold();
    const vt::Place end{terminal->screen_line() + terminal->rows() - 1, terminal->columns() - 1};
    const vt::Place start{terminal->first_line(), 0};
    vt::Place from = selection_ ? std::min(selection_->from, selection_->to) : backwards ? end : start;
    if (selection_ && !backwards) ++from.column;
    found = terminal->find(wanted, from, backwards);
    if (!found) found = terminal->find(wanted, backwards ? end : start, backwards);  // from the other end
    if (!found) return false;
    selection_ = Selection{.from = found->first, .to = found->second};
    to = static_cast<int>(terminal->screen_line() - found->first.line);
  }
  // In view already, or else in the middle.
  if (to > scrolled_ || to <= scrolled_ - size_.rows) scroll_to(to + size_.rows / 2);
  redraw_soon();
  return true;
}

// --- the mouse

void Screen::pixel_at_pointer(int &px, int &py) const {
  const double s = scale();
  px = static_cast<int>(Ntk::event_x() * s);
  py = static_cast<int>(Ntk::event_y() * s);
}

// `between`: the place whose edge is nearest, for the end of a selection.
vt::Place Screen::place_at_pointer(bool between) const {
  int px = 0, py = 0;
  pixel_at_pointer(px, py);
  const int margin = static_cast<int>(kMargin * scale());
  px -= margin;
  py -= margin;
  const int width = font_->cell_width();
  if (between) px += width / 2;
  const int column = px < 0 ? 0 : px / width, row = py < 0 ? 0 : py / font_->cell_height();
  return {screen_line_ - scrolled_ + std::clamp(row, 0, size_.rows - 1),
          std::clamp(column, 0, between ? size_.columns : size_.columns - 1)};
}

// To the program, if it wants the mouse; Shift keeps it for the user.
bool Screen::tell_mouse(MouseEvent event, int button) {
  if (!session_ || Ntk::event_shift() || scrolled_ > 0) return false;
  const vt::Place at = place_at_pointer();
  std::string bytes;
  {
    const Session::Hold terminal = session_->hold();
    if (terminal->mouse() == vt::MouseMode::Off) return false;
    if (event == MouseEvent::Move && at == told_) return true;
    bytes = mouse_bytes(event, button, at.column, static_cast<int>(at.line - screen_line_), held_keys(), *terminal);
  }
  told_ = at;
  session_->send(bytes);
  return true;
}

int Screen::push() {
  surface_->take_focus();
  int px = 0, py = 0;
  pixel_at_pointer(px, py);
  const double s = scale();
  const int width = static_cast<int>(w() * s), bar = static_cast<int>(kBarWidth * s);
  if (Ntk::event_button() == NTK_LEFT_MOUSE && px >= width - bar && frame_.history > 0 &&
      (bar_ > 0 || options_.scroll_bar == ScrollBar::Shown)) {
    const Look look{.width = width, .height = static_cast<int>(h() * s), .scrolled = scrolled_, .bar_width = bar};
    const Handle handle = scroll_handle(look, frame_.history, frame_.rows);
    moving_bar_ = true;
    bar_offset_ = py >= handle.y && py < handle.y + handle.h ? py - handle.y : handle.h / 2;
    return drag();
  }
  const int button = Ntk::event_button() - NTK_LEFT_MOUSE;
  if (Ntk::event_ctrl() && button == 0 && !link_.empty()) {
    if (host_.open) host_.open(link_);
    return 1;
  }
  if (button <= 2 && tell_mouse(MouseEvent::Press, button)) {
    pressed_ = button;
    return 1;
  }
  if (Ntk::event_button() == NTK_MIDDLE_MOUSE) {
    paste(false);
    return 1;
  }
  if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
    if (!session_) return 1;
    if (options_.right_click == RightClick::Paste && !Ntk::event_ctrl()) {
      paste(true);
      return 1;
    }
    // The terminal is held no longer than for the question: the menu needs it too.
    const std::string link = link_at(place_at_pointer());
    if (host_.menu) host_.menu(link);
    return 1;
  }
  if (Ntk::event_button() != NTK_LEFT_MOUSE || !session_) return 1;
  if (Ntk::event_shift() && selection_) {
    selecting_ = true;
    extend_selection();
    return 1;
  }
  const int clicks = Ntk::event_clicks() % 3;
  unit_ = clicks == 0 ? Unit::Letter : clicks == 1 ? Unit::Word : Unit::Line;
  selecting_ = true;
  selection_.reset();
  anchor_ = anchor_end_ = place_at_pointer(unit_ == Unit::Letter);
  if (unit_ != Unit::Letter) {
    const vt::Place at = place_at_pointer();
    const Session::Hold terminal = session_->hold();
    std::tie(anchor_, anchor_end_) = unit_ == Unit::Word ? terminal->word_at(at) : terminal->line_at(at);
    selection_ = Selection{.from = anchor_, .to = anchor_end_};
  }
  redraw_soon();
  return 1;
}

void Screen::extend_selection() {
  if (!session_) return;
  if (unit_ == Unit::Letter) {
    // Both are edges between places here; a selection has the places between them.
    const vt::Place now = place_at_pointer(true);
    auto [from, to] = std::minmax({anchor_, now});
    const bool block = Ntk::event_alt() != 0;
    if (block) {
      const auto [left, right] = std::minmax(anchor_.column, now.column);
      if (left == right) selection_.reset();
      else selection_ = Selection{.from = {from.line, left}, .to = {to.line, right - 1}, .block = true};
    } else if (from == to) {
      selection_.reset();
    } else {
      vt::Place last = to;
      if (--last.column < 0) last = {last.line - 1, size_.columns - 1};
      if (from.column >= size_.columns) from = {from.line + 1, 0};
      if (from > last) selection_.reset();
      else selection_ = Selection{.from = from, .to = last};
    }
  } else {
    const vt::Place at = place_at_pointer();
    const Session::Hold terminal = session_->hold();
    const auto [from, to] = unit_ == Unit::Word ? terminal->word_at(at) : terminal->line_at(at);
    selection_ = Selection{.from = std::min(anchor_, from), .to = std::max(anchor_end_, to)};
  }
  redraw_soon();
}

int Screen::drag() {
  int px = 0, py = 0;
  pixel_at_pointer(px, py);
  const int height = static_cast<int>(h() * scale());
  if (moving_bar_) {
    const Look look{.width = 1, .height = height, .scrolled = scrolled_,
                    .bar_width = static_cast<int>(kBarWidth * scale())};
    const Handle handle = scroll_handle(look, frame_.history, frame_.rows);
    const int room = std::max(height - handle.h, 1);
    const int top = std::clamp(py - bar_offset_, 0, room);
    scroll_to(static_cast<int>(std::lround(frame_.history * (1 - static_cast<double>(top) / room))));
    return 1;
  }
  if (pressed_ != kNoButton) {
    tell_mouse(MouseEvent::Move, pressed_);
    return 1;
  }
  if (!selecting_) return 1;
  extend_selection();
  // Outside of the window it goes on by itself.
  if ((py < 0 || py >= height) && !Ntk::has_timeout(on_drag, this)) Ntk::add_timeout(kDragStep, on_drag, this);
  return 1;
}

void Screen::on_drag(void *self) {
  auto *screen = static_cast<Screen *>(self);
  if (!screen->selecting_) return;
  const int py = Ntk::event_y();
  if (py >= 0 && py < screen->h()) return;
  screen->scroll_by(py < 0 ? 1 : -1);
  screen->extend_selection();
  Ntk::repeat_timeout(kDragStep, on_drag, self);
}

int Screen::release() {
  if (moving_bar_) {
    moving_bar_ = false;
    show_bar();
    return 1;
  }
  if (pressed_ != kNoButton) {
    tell_mouse(MouseEvent::Release, pressed_);
    pressed_ = kNoButton;
    return 1;
  }
  if (!selecting_) return 1;
  selecting_ = false;
  if (selection_ && session_) {
    const std::string text = session_->hold()->text(selection_->from, selection_->to, selection_->block);
    Ntk::copy(text.c_str(), static_cast<int>(text.size()), 0);  // for the middle button
    if (options_.copy_on_select && !text.empty()) Ntk::copy(text.c_str(), static_cast<int>(text.size()), 1);
  }
  return 1;
}

int Screen::wheel() {
  if (!session_) return 0;
  wheel_rest_ += Ntk::event_dy();
  const int steps = static_cast<int>(wheel_rest_);
  wheel_rest_ -= steps;
  if (steps == 0) return 1;
  const int count = std::abs(steps);
  if (tell_mouse(MouseEvent::Press, steps < 0 ? kWheelUp : kWheelDown)) {
    for (int i = 1; i < count; ++i) tell_mouse(MouseEvent::Press, steps < 0 ? kWheelUp : kWheelDown);
    return 1;
  }
  std::string keys;
  {
    const Session::Hold terminal = session_->hold();
    if (terminal->alternate() && terminal->wheel_as_keys()) {
      // Such programs have no history here, but they know the arrow keys.
      constexpr int kUpKey = 0xff52, kDownKey = 0xff54;
      for (int i = 0; i < count * kWheelLines; ++i) keys += key_bytes(steps < 0 ? kUpKey : kDownKey, {}, {}, *terminal);
    }
  }
  if (!keys.empty()) session_->send(keys);
  else scroll_by(-steps * kWheelLines);
  return 1;
}

std::string Screen::link_at(vt::Place at, vt::Place *from, vt::Place *to) const {
  std::string link = session_->hold()->link_at(at, from, to);
  if (!link.empty()) return link;
  // The disk may be slow, so the terminal isn't held meanwhile.
  const std::vector<vt::Terminal::Name> names = session_->hold()->names_at(at);
  if (names.empty()) return {};
  const std::filesystem::path folder = session_->folder();
  for (const vt::Terminal::Name &name : names) {
    std::filesystem::path path = name.text;
    if (const char *home = std::getenv("HOME"); home && name.text.starts_with("~/")) path = std::filesystem::path(home) / name.text.substr(2);
    if (path.is_relative() && folder.empty()) continue;  // nobody knows where the shell is
    path = (folder / path).lexically_normal();
    std::error_code error;
    if (!std::filesystem::exists(path, error)) continue;
    if (from) *from = name.from;
    if (to) *to = name.to;
    return path.string();
  }
  return {};
}

// Addresses and files can be opened while Ctrl is held.
void Screen::hover() {
  std::string link;
  std::optional<std::pair<vt::Place, vt::Place>> where;
  const bool control = Ntk::event_ctrl() != 0;
  if (session_ && (control || options_.links_on_hover) && Ntk::belowmouse() == surface_) {
    vt::Place from, to;
    link = link_at(place_at_pointer(), &from, &to);
    if (!link.empty()) where = std::pair{from, to};
  }
  if (where == link_place_) return;
  link_ = std::move(link);
  link_place_ = where;
  surface_->cursor(where && control ? NTK_CURSOR_HAND : NTK_CURSOR_INSERT);
  redraw_soon();
}

int Screen::move() {
  hide_pointer(false);
  hover();
  int px = 0, py = 0;
  pixel_at_pointer(px, py);
  if (px >= static_cast<int>((w() - kBarWidth) * scale()) && frame_.history > 0) show_bar();
  tell_mouse(MouseEvent::Move, kNoButton);
  return 1;
}

int Screen::event(int event) {
  switch (event) {
    case NTK_FOCUS:
    case NTK_UNFOCUS:
      focused_ = event == NTK_FOCUS;
      if (focused_ && host_.focused) host_.focused(this);
      if (session_ && session_->hold()->focus_events()) session_->send(focused_ ? "\x1b[I" : "\x1b[O");
      restart_blinking();
      return 1;
    case NTK_KEYDOWN:
      hover();
      return key();
    case NTK_KEYUP: hover(); return 0;
    case NTK_SHORTCUT: return host_.shortcut && host_.shortcut() ? 1 : 0;
    case NTK_ENTER:
      surface_->cursor(NTK_CURSOR_INSERT);
      return 1;
    case NTK_LEAVE: hover(); return 1;
    case NTK_MOVE: return move();
    case NTK_PUSH: return push();
    case NTK_DRAG: return drag();
    case NTK_RELEASE: return release();
    case NTK_MOUSEWHEEL: return wheel();
    case NTK_PASTE: {
      if (!session_) return 1;
      const std::string text(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length()));
      const bool bracketed = session_->hold()->bracketed_paste();
      // A shell that knows about pasting waits for Enter; others run each line at once.
      if (!bracketed && options_.ask_before_paste && text.find('\n') != std::string::npos && host_.may_paste &&
          !host_.may_paste(text))
        return 1;
      if (session_) type(paste_bytes(text, bracketed));
      return 1;
    }
    default: return 0;
  }
}

}  // namespace nexo
