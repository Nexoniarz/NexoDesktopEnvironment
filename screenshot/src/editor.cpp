// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "editor.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "apps.hpp"
#include "area.hpp"
#include "ask_for_files.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "output.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 1040, kHeight = 700, kLeastWidth = 660, kLeastHeight = 480;
constexpr int kBar = 56, kKey = 36, kGap = 8, kSide = 56, kFoot = 30;
constexpr double kStep = 1.25;

}  // namespace

std::optional<Shot> shoot(What what) {
  std::optional<Shot> shot = grab_screen();
  if (!shot) {
    std::fputs(_("nexo-screenshot: the X server doesn't give a picture of the screen\n"), stderr);
    return std::nullopt;
  }
  std::optional<Area> area = shot->area();
  if (what == What::Window) {
    area = active_window();
    if (!area) std::fputs(_("nexo-screenshot: there is no active window\n"), stderr);
  } else if (what == What::Monitor) {
    int pointer_x = 0, pointer_y = 0, x = 0, y = 0, w = 0, h = 0;
    Ntk::get_mouse(pointer_x, pointer_y);
    const int screen = Ntk::screen_num(pointer_x, pointer_y);
    Ntk::screen_xywh(x, y, w, h, screen);
    const float scale = Ntk::screen_scale(screen);
    const auto pixels = [scale](int units) { return static_cast<int>(std::lround(static_cast<float>(units) * scale)); };
    area = Area{pixels(x), pixels(y), pixels(w), pixels(h)};
  } else if (what == What::Part) {
    close_menus();  // they are in the picture already
    area = AreaWindow(*shot).choose();
  }
  if (!area) return std::nullopt;
  Shot picture = cut(*shot, *area);
  if (picture.area().empty()) return std::nullopt;
  return picture;
}

Editor::Editor(Shot picture, fs::path file)
    : N_Double_Window(kWidth, kHeight), file_(std::move(file)), settings_([this] { redraw(); }) {
  xclass("nexo-screenshot");
  color(N_Relief::color(RELIEF_PLANE));
  callback([](N_Widget *, void *self) { static_cast<Editor *>(self)->leave(); }, this);
  canvas_ = new Canvas([this] { tell(); });
  for (int i = 0; i < kTools; ++i) {
    const Tool tool = static_cast<Tool>(i);
    tools_[static_cast<std::size_t>(i)] = new ToolKey(tool, [this, tool] { choose_tool(tool); });
  }
  for (std::size_t i = 0; i < kColours.size(); ++i) colours_[i] = new ColourKey(kColours[i], [this, i] { choose_pen(kColours[i], width_); });
  for (std::size_t i = 0; i < kWidths.size(); ++i) widths_[i] = new WidthKey(kWidths[i], [this, i] { choose_pen(rgb_, i); });
  const auto add_words = [](const char *words, Relief_Style style, std::function<void()> run) {
    auto *key = new N_Button(0, 0, 10, kKey);
    key->copy_label(words);
    key->visible_focus(0);
    N_Relief::style(key, style);
    key->on(std::move(run));
    return key;
  };
  take_ = add_words(_("New picture"), RELIEF_STYLE_KEY, [this] { take_menu(); });
  undo_ = add_key("edit-undo-symbolic", _("Undo"), [this] { canvas_->undo(); });
  redo_ = add_key("edit-redo-symbolic", _("Do it again"), [this] { canvas_->redo(); });
  turn_ = add_key("object-rotate-right-symbolic", _("Turn to the right"), [this] { canvas_->turn(); });
  crop_ = add_words(_("Cut to the chosen part"), RELIEF_STYLE_KEY, [this] { canvas_->crop(); });
  copy_ = add_words(_("Copy"), RELIEF_STYLE_KEY, [this] { copy(); });
  save_ = add_words(_("Save"), RELIEF_STYLE_PRIMARY, [this] { save(); });
  more_ = add_key("open-menu-symbolic", _("Menu"), [this] { more_menu(); });
  text_ = new N_Box(0, 0, 10, 10);
  text_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  text_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  text_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  end();
  resizable(canvas_);
  size_range(kLeastWidth, kLeastHeight);
  place();
  choose_tool(Tool::Select);
  choose_pen(rgb_, width_);
  canvas_->show_picture(std::move(picture));
  kept_ = canvas_->drawing().state();
  canvas_->take_focus();
}

Editor::~Editor() { Ntk::remove_timeout(on_take, this); }

N_Button *Editor::add_key(const char *icon, const std::string &name, std::function<void()> run) {
  constexpr int kIcon = 18;
  auto *key = new N_Button(0, 0, kKey, kKey);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  key->image(find_icon(icon, kIcon));
  key->deimage(first_icon({icon}, kIcon, N_Relief::color(RELIEF_LINE)));
  key->copy_tooltip(name.c_str());
  key->visible_focus(0);  // the picture keeps the keyboard
  key->on(std::move(run));
  return key;
}

void Editor::place() {
  constexpr int kWords = 100, kLongWords = 180, kSmall = 26;
  const int top = (kBar - kKey) / 2;
  int left = kGap;
  const auto from_left = [&](N_Widget *widget, int width) {
    widget->resize(left, top, width, kKey);
    left += width + kGap / 2;
  };
  from_left(take_, 130);
  left += kGap;
  for (N_Widget *key : {undo_, redo_, turn_}) from_left(key, kKey);
  int right = w() - kGap;
  const auto from_right = [&](N_Widget *widget, int width) {
    right -= width;
    widget->resize(right, top, width, kKey);
    right -= kGap;
  };
  from_right(more_, kKey);
  from_right(save_, kWords);
  from_right(copy_, kWords);
  left += kGap;
  crop_->resize(left, top, std::clamp(right - left, 1, kLongWords), kKey);

  // Two columns at the left: the tools, the colours, and how thick.
  const int column = (kSide - 4) / 2;
  int at = kBar;
  const auto rows = [&](auto &keys, int high) {
    for (std::size_t i = 0; i < keys.size(); ++i) keys[i]->resize(2 + static_cast<int>(i % 2) * column, at + static_cast<int>(i / 2) * high, column, high);
    at += static_cast<int>((keys.size() + 1) / 2) * high + 2 * kGap;
  };
  rows(tools_, kSmall + 6);
  rows(colours_, kSmall);
  rows(widths_, kSmall);
  canvas_->resize(kSide, kBar, w() - kSide, h() - kBar - kFoot);
  text_->resize(kSide + kGap, h() - kFoot, w() - kSide - 2 * kGap, kFoot);
}

void Editor::resize(int px, int py, int pw, int ph) {
  N_Double_Window::resize(px, py, pw, ph);
  if (!text_) return;  // still being made
  place();
  redraw();
}

void Editor::say(const std::string &text) {
  said_ = text;
  tell();
}

void Editor::tell() {
  if (!text_) return;
  const Shot &picture = canvas_->drawing().picture();
  const Drawing &drawing = canvas_->drawing();
  const auto enable = [](N_Widget *key, bool on) { on ? key->activate() : key->deactivate(); };
  enable(undo_, drawing.can_undo());
  enable(redo_, drawing.can_redo());
  enable(crop_, canvas_->part().has_value());
  const std::string name = file_.empty() ? std::string(_("New picture")) : printable(file_.filename().string());
  copy_label((name + (drawing.state() != kept_ ? " *" : "")).c_str());
  constexpr int kPercent = 100;
  std::string text = std::to_string(picture.w) + " × " + std::to_string(picture.h) + "   " + std::to_string(std::lround(canvas_->zoom() * kPercent)) + "%";
  if (const auto &part = canvas_->part())
    text += "   " + nde::format(_("Chosen: %s"), std::to_string(part->w) + " × " + std::to_string(part->h));
  if (!said_.empty()) text += "   " + said_;
  text_->copy_label(text.c_str());
}

void Editor::choose_tool(Tool tool) {
  for (int i = 0; i < kTools; ++i) tools_[static_cast<std::size_t>(i)]->choose(static_cast<Tool>(i) == tool);
  canvas_->use(tool);
}

void Editor::choose_pen(std::uint32_t rgb, std::size_t width) {
  canvas_->finish_text();
  rgb_ = rgb;
  width_ = width;
  for (std::size_t i = 0; i < kColours.size(); ++i) colours_[i]->choose(kColours[i] == rgb);
  for (std::size_t i = 0; i < kWidths.size(); ++i) widths_[i]->choose(i == width);
  canvas_->pen(rgb, width);
}

// --- where it goes ---------------------------------------------------------------------

void Editor::copy() {
  canvas_->finish_text();
  const Drawing &drawing = canvas_->drawing();
  const auto &part = canvas_->part();
  std::string png = png_of(part ? cut(drawing.picture(), *part) : drawing.picture());
  if (png.empty()) return n_alert("%s", _("The picture can't be copied."));
  clipboard_.reset();  // both listen with the same function, and NTK takes it away by that
  clipboard_ = std::make_unique<PictureClipboard>(std::move(png), [] {});
  if (!clipboard_->ours()) return n_alert("%s", _("The picture can't be copied."));
  if (!part) kept_ = drawing.state();
  say(part ? _("The chosen part is on the clipboard.") : _("The picture is on the clipboard."));
}

bool Editor::write(const fs::path &file) {
  canvas_->finish_text();
  if (!write_picture(file, png_of(canvas_->drawing().picture()))) {
    n_alert(_("The picture can't be saved as %s."), printable(file.string()).c_str());
    return false;
  }
  file_ = file;
  kept_ = canvas_->drawing().state();
  say(nde::format(_("Saved in %s"), printable(file.parent_path().string())));
  return true;
}

// A new one gets a name by itself. One of another kind stays as it is, with the PNG beside it.
bool Editor::save() {
  fs::path file = file_.empty() ? new_file() : file_;
  if (!file_.empty() && file.extension() != ".png") {
    file = file.parent_path() / free_name(file.parent_path(), file.stem().string() + ".png");
  }
  return write(file);
}

void Editor::save_as() {
  canvas_->finish_text();
  FileQuestion question;
  question.kind = FileQuestion::Kind::Save;
  question.title = _("Save the picture");
  const fs::path now = file_.empty() ? new_file() : file_;
  question.name = now.stem().string() + ".png";
  question.where = now.parent_path();
  question.filters = {{_("PNG pictures"), {"*.png"}}};
  question.parent = id_of(*this);
  file_window_ = ask_for_files(question, [this](const FileAnswer &answer, bool worked) {
    const auto old = std::move(file_window_);
    if (!worked) return n_alert("%s", _("The file manager can't be started."));
    if (answer.files.empty()) return;
    fs::path file = answer.files[0];
    if (file.extension() != ".png") file += ".png";
    write(file);
  });
}

bool Editor::may_lose() {
  canvas_->finish_text();
  if (canvas_->drawing().state() == kept_) return true;
  const int answer = n_choice("%s", _("Cancel"), _("Save"), _("Don't save"), _("What you have drawn isn't saved."));
  return answer == 1 ? save() : answer == 2;
}

void Editor::leave() {
  if (may_lose()) hide();
}

// --- another one ------------------------------------------------------------------------

void Editor::take(What what) {
  if (!may_lose()) return;
  what_ = what;
  taking_ = true;
  hide();
  constexpr double kGone = 0.4;  // seconds until the window has faded away, and another one is active
  Ntk::add_timeout(delay_ + kGone, on_take, this);
}

void Editor::on_take(void *data) {
  auto *self = static_cast<Editor *>(data);
  if (std::optional<Shot> picture = shoot(self->what_)) {
    self->file_.clear();
    self->said_.clear();
    self->canvas_->show_picture(std::move(*picture));
    self->kept_ = self->canvas_->drawing().state();
    self->tell();
  }
  self->show();
  self->taking_ = false;
}

void Editor::take_menu() {
  Menu menu;
  menu.add(_("The whole screen"), "video-display-symbolic", [this] { take(What::Screen); });
  if (Ntk::screen_count() > 1) menu.add(_("The monitor with the pointer"), "video-display-symbolic", [this] { take(What::Monitor); });
  menu.add(_("The active window"), "window-new-symbolic", [this] { take(What::Window); });
  menu.add(_("A part of the screen…"), "edit-select-all-symbolic", [this] { take(What::Part); });
  menu.divider();
  for (const int seconds : {0, 3, 5, 10})
    menu.add_check(seconds == 0 ? std::string(_("At once")) : nde::format(ngettext("After %d second", "After %d seconds", static_cast<unsigned long>(seconds)), seconds),
                   delay_ == seconds, [this, seconds] { delay_ = seconds; });
  menu.show_at(*take_);
}

void Editor::more_menu() {
  Menu menu;
  menu.add(_("Save as…"), "document-save-as-symbolic", [this] { save_as(); });
  menu.show_key(NTK_CTRL | NTK_SHIFT | 's');
  menu.add(_("Show in the file manager"), "folder-open-symbolic", [this] {
    if (const int error = launch({"nexo-files", "--", file_.string()}, {})) n_alert(_("\"%s\" can't be started: %s"), "nexo-files", std::strerror(error));
  });
  std::error_code error;
  if (!fs::exists(file_, error) || !has_program("nexo-files")) menu.disable_last();
  menu.divider();
  menu.add(_("Choose all"), "edit-select-all-symbolic", [this] { choose_tool(Tool::Select); canvas_->choose_all(); });
  menu.show_key(NTK_CTRL | 'a');
  menu.add(_("Remove what is chosen"), "edit-delete-symbolic", [this] { canvas_->remove_chosen(); });
  menu.show_key(NTK_Delete);
  if (canvas_->part() || !canvas_->has_chosen()) menu.disable_last();
  menu.divider();
  menu.add(_("All of the picture"), "zoom-fit-best-symbolic", [this] { canvas_->fit(); });
  menu.show_key(NTK_CTRL | '0');
  menu.add(_("Original size"), "zoom-original-symbolic", [this] { canvas_->own_size(); });
  menu.show_key(NTK_CTRL | '1');
  menu.show_at(*more_);
}

bool Editor::press_key() {
  const int key = Ntk::event_key();
  if (key == NTK_Escape) {
    if (!canvas_->escape()) leave();
    return true;
  }
  if (Ntk::event_ctrl()) {
    const bool shift = Ntk::event_shift() != 0;
    switch (key) {
      case 'c': copy(); return true;
      case 's': shift ? save_as() : static_cast<void>(save()); return true;
      case 'z': shift ? canvas_->redo() : canvas_->undo(); return true;
      case 'y': canvas_->redo(); return true;
      case 'a': choose_tool(Tool::Select); canvas_->choose_all(); return true;
      case 'n': take(what_); return true;
      case 'w': case 'q': leave(); return true;
      case '0': canvas_->fit(); return true;
      case '1': canvas_->own_size(); return true;
      case '+': case '=': case NTK_KP + '+': canvas_->zoom_by(kStep); return true;
      case '-': case NTK_KP + '-': canvas_->zoom_by(1 / kStep); return true;
      default: return false;
    }
  }
  if (Ntk::event_state(NTK_ALT | NTK_META)) return false;
  if (key >= '0' && key <= '9') {
    choose_tool(static_cast<Tool>((key - '0' + kTools - 1) % kTools));
    return true;
  }
  if (key == NTK_Delete || key == NTK_BackSpace) canvas_->remove_chosen();
  else if (key == NTK_Enter || key == NTK_KP_Enter) canvas_->crop();
  else return false;
  return true;
}

int Editor::handle(int event) {
  // The line for text gets what it has a use for first.
  if (N_Double_Window::handle(event)) return 1;
  if (event == NTK_KEYBOARD) return press_key();
  // Escape would close the window as a shortcut.
  return event == NTK_SHORTCUT && Ntk::event_key() == NTK_Escape ? press_key() : 0;
}

}  // namespace nde
