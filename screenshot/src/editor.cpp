// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "editor.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Check_Button.H>
#include <NTK/N_Color_Chooser.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Spinner.H>
#include <NTK/N_Value_Slider.H>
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
#include "effects.hpp"
#include "file_work.hpp"
#include "form.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "output.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 1040, kHeight = 700, kLeastWidth = 760, kLeastHeight = 530;
constexpr int kBar = 56, kKey = 36, kGap = 8, kSide = 56, kFoot = 30;
constexpr double kStep = 1.25;

}  // namespace

std::optional<Shot> shoot(What what, Wishes *wishes) {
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
    const auto choice = AreaWindow(*shot, windows_on_screen(), wishes && wishes->at_once).choose();
    area = choice ? std::optional(choice->area) : std::nullopt;
    if (choice && wishes) wishes->edit = choice->edit;
    if (choice && choice->delay > 0) {  // the same place, as it is then
      count_down(choice->delay);
      shot = grab_screen();
      if (!shot) return std::nullopt;
    }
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
  canvas_ = new Canvas([this] { tell(); }, [this](std::uint32_t rgb) {
    choose_pen(rgb, width_);
    choose_tool(before_);
  });
  for (int i = 0; i < kTools; ++i) {
    const Tool tool = static_cast<Tool>(i);
    tools_[static_cast<std::size_t>(i)] = new ToolKey(tool, [this, tool] { choose_tool(tool); });
  }
  for (std::size_t i = 0; i < kColours.size(); ++i) colours_[i] = new ColourKey(kColours[i], [this, i] { choose_pen(kColours[i], width_); });
  for (std::size_t i = 0; i < kWidths.size(); ++i) widths_[i] = new WidthKey(kWidths[i], [this, i] { choose_pen(rgb_, i); });
  own_ = new ColourKey(kColours[0], [this] { choose_any_colour(); });
  any_ = new ColourKey(0, [this] { choose_any_colour(); });
  any_->any();
  own_->copy_tooltip(_("Another colour…"));
  fill_ = new FillKey([this](bool filled) { choose_fill(filled); });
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
  turn_ = add_key("object-rotate-right-symbolic", _("Turn to the right"), [this] { canvas_->turn(1); });
  picture_ = add_words(_("Picture"), RELIEF_STYLE_KEY, [this] { picture_menu(); });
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
  left += kGap;
  from_left(picture_, kWords);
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
  const auto rows = [&](const std::vector<N_Widget *> &keys, int high) {
    for (std::size_t i = 0; i < keys.size(); ++i) keys[i]->resize(2 + static_cast<int>(i % 2) * column, at + static_cast<int>(i / 2) * high, column, high);
    at += static_cast<int>((keys.size() + 1) / 2) * high + 2 * kGap;
  };
  rows({tools_.begin(), tools_.end()}, kSmall + 6);
  std::vector<N_Widget *> colours{colours_.begin(), colours_.end()}, widths{widths_.begin(), widths_.end()};
  colours.insert(colours.end(), {own_, any_});
  widths.push_back(fill_);
  rows(colours, kSmall);
  rows(widths, kSmall);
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
  if (tool != Tool::Pick) before_ = tool;
  tool_ = tool;
  canvas_->use(tool);
}

void Editor::choose_pen(std::uint32_t rgb, std::size_t width) {
  canvas_->finish_text();
  rgb_ = rgb;
  width_ = width;
  for (std::size_t i = 0; i < kColours.size(); ++i) colours_[i]->choose(kColours[i] == rgb);
  const bool is_own = std::ranges::find(kColours, rgb) == kColours.end();
  if (is_own) own_->colour(rgb);
  own_->choose(is_own);
  for (std::size_t i = 0; i < kWidths.size(); ++i) widths_[i]->choose(i == width);
  canvas_->pen(rgb, width);
}

void Editor::choose_fill(bool filled) {
  fill_->choose(filled);
  canvas_->fill(filled);
}

void Editor::choose_any_colour() {
  auto r = static_cast<uchar>(rgb_ >> 16), g = static_cast<uchar>(rgb_ >> 8), b = static_cast<uchar>(rgb_);
  if (n_color_chooser(_("Another colour"), r, g, b) == 0) return;
  choose_pen(static_cast<std::uint32_t>(r) << 16 | static_cast<std::uint32_t>(g) << 8 | b, width_);
}

// --- the picture as a whole --------------------------------------------------------------

void Editor::picture_menu() {
  Menu menu;
  menu.add(_("Turn to the left"), "object-rotate-left-symbolic", [this] { canvas_->turn(3); });
  menu.add(_("Turn to the right"), "object-rotate-right-symbolic", [this] { canvas_->turn(1); });
  menu.add(_("Swap left and right"), "object-flip-horizontal-symbolic", [this] { canvas_->mirror(true); });
  menu.add(_("Swap top and bottom"), "object-flip-vertical-symbolic", [this] { canvas_->mirror(false); });
  menu.add(_("Size of the picture…"), "view-fullscreen-symbolic", [this] { ask_size(); });
  menu.divider();
  menu.add(_("Brightness and colours…"), "display-brightness-symbolic", [this] { ask_colours(); });
  const auto add = [&](const char *name, Effect effect) {
    menu.add(name, [this, effect] { canvas_->change([effect](Shot &shot, const Area &area) { apply(shot, area, effect); }); });
  };
  add(_("Without colours"), Effect::Grey);
  add(_("Like an old photo"), Effect::Sepia);
  add(_("Opposite colours"), Effect::Invert);
  add(_("Sharper"), Effect::Sharpen);
  add(_("Softer"), Effect::Blur);
  menu.show_at(*picture_);
}

void Editor::ask_size() {
  canvas_->finish_text();
  constexpr int kMost = 16384;  // pixels to each side, and in the picture as many as in a square of half of it
  const int old_w = canvas_->drawing().picture().w, old_h = canvas_->drawing().picture().h;
  N_Group::current(nullptr);
  Form form(_("Size of the picture"), "nexo-screenshot");
  auto *wide = form.add<N_Spinner>(_("Width"));
  auto *high = form.add<N_Spinner>(_("Height"));
  for (N_Spinner *field : {wide, high}) {
    field->range(1, kMost);
    field->step(1);
    field->when(NTK_WHEN_CHANGED);
  }
  wide->value(old_w);
  high->value(old_h);
  auto *same = form.add<N_Check_Button>("");
  same->copy_label(_("Keep the proportions"));
  same->value(1);
  form.add_hint("");
  const auto other = [](double value, int from, int to) { return std::clamp<double>(std::lround(value * to / from), 1, kMost); };
  wide->on([&] {
    if (same->value()) high->value(other(wide->value(), old_w, old_h));
  });
  high->on([&] {
    if (same->value()) wide->value(other(high->value(), old_h, old_w));
  });
  wide->take_focus();
  const bool good = form.run(_("Change"), [&] {
    const bool fits = wide->value() * high->value() <= static_cast<double>(kMost) * kMost / 4;
    form.hint(fits ? "" : _("This is too large."));
    return fits;
  });
  if (good) canvas_->resize_picture(static_cast<int>(wide->value()), static_cast<int>(high->value()));
}

void Editor::ask_colours() {
  N_Group::current(nullptr);
  Form form(_("Brightness and colours"), "nexo-screenshot");
  constexpr int kMost = 100;
  // The picture follows, but not each pixel that the slider moves: large pictures take a moment.
  constexpr double kPause = 0.04;
  Adjustment now;
  const std::function<void()> show = [this, &now] { canvas_->try_change([&now](Shot &shot, const Area &area) { adjust(shot, area, now); }); };
  const auto on_pause = [](void *run) { (*static_cast<const std::function<void()> *>(run))(); };
  void *const data = const_cast<std::function<void()> *>(&show);
  const auto add = [&](const char *name, int &value) {
    auto *slider = form.add<N_Value_Slider>(name);
    slider->type(NTK_HOR_NICE_SLIDER);
    slider->bounds(-kMost, kMost);
    slider->step(1);
    slider->value(0);
    slider->on([slider, &value, on_pause, data] {
      value = static_cast<int>(slider->value());
      if (!Ntk::has_timeout(on_pause, data)) Ntk::add_timeout(kPause, on_pause, data);
    });
    return slider;
  };
  add(_("Brightness"), now.brightness)->take_focus();
  add(_("Contrast"), now.contrast);
  add(_("Strength of the colours"), now.saturation);
  add(_("Warmth"), now.warmth);
  if (canvas_->part()) form.add_hint(_("Only the chosen part is changed."));
  form.position(x() + kSide, y() + kBar);  // in a corner: one looks at the picture meanwhile
  const bool good = form.run(_("Use it"), [] { return true; });
  Ntk::remove_timeout(on_pause, data);
  canvas_->try_change({});
  if (good && now != Adjustment{}) canvas_->change([&now](Shot &shot, const Area &area) { adjust(shot, area, now); });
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

void Editor::open() {
  if (!may_lose()) return;
  FileQuestion question;
  question.title = _("Open a picture");
  question.filters = {{_("Pictures"), {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.gif", "*.bmp", "*.svg", "*.PNG", "*.JPG", "*.JPEG"}}};
  question.parent = id_of(*this);
  if (!file_.empty()) question.where = file_.parent_path();
  file_window_ = ask_for_files(question, [this](const FileAnswer &answer, bool worked) {
    const auto old = std::move(file_window_);
    if (!worked) return n_alert("%s", _("The file manager can't be started."));
    if (!answer.files.empty()) open_file(answer.files[0]);
  });
}

void Editor::open_file(const fs::path &file) {
  std::optional<Shot> picture = read_picture(file);
  if (!picture) return n_alert(_("%s can't be shown as a picture."), printable(file.filename().string()).c_str());
  file_ = file;
  said_.clear();
  canvas_->show_picture(std::move(*picture));
  kept_ = canvas_->drawing().state();
  tell();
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
  if (settings_.available()) {
    menu.divider();
    const bool always = settings_.text(kScreenshotShow) == "always";
    menu.add_check(_("Every picture of the screen comes into this window"), always,
                   [this, always] { settings_.set(kScreenshotShow, std::string(always ? "usual" : "always")); });
  }
  menu.show_at(*take_);
}

void Editor::more_menu() {
  Menu menu;
  menu.add(_("Open a picture…"), "document-open-symbolic", [this] { open(); });
  menu.show_key(NTK_CTRL | 'o');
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
      case 'o': open(); return true;
      case 'w': case 'q': leave(); return true;
      case '0': canvas_->fit(); return true;
      case '1': canvas_->own_size(); return true;
      case '+': case '=': case NTK_KP + '+': canvas_->zoom_by(kStep); return true;
      case '-': case NTK_KP + '-': canvas_->zoom_by(1 / kStep); return true;
      default: return false;
    }
  }
  if (Ntk::event_state(NTK_ALT | NTK_META)) return false;
  for (int i = 0; i < kTools; ++i)
    if (const auto tool = static_cast<Tool>(i); key == tool_key(tool)) {
      choose_tool(tool);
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
