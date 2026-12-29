// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "options_window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Spinner.H>
#include <NTK/N_Switch.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <utility>

#include "fit.hpp"
#include "i18n.hpp"

namespace nde {

namespace {

// In a menu "/" would open another one, and "&" underline a letter.
std::string for_menu(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '/' || c == '\\' || c == '_') out += '\\';
    if (c == '&') out += '&';
    out += c;
  }
  return out;
}

std::string percent(int value) { return std::to_string(value) + " %"; }

// Shows a shortcut, and after a click waits for another. NTK's own one keeps
// the letter that Shift makes of a key, and not the key.
class KeyButton : public N_Button {
 public:
  KeyButton(int x, int y, int w, int h, std::string shown, bool alone, std::function<void(Shortcut)> pressed)
      : N_Button(x, y, w, h), shown_(std::move(shown)), alone_(alone), pressed_(std::move(pressed)) {
    copy_label(shown_.c_str());
    on([this] {
      waits_ = true;
      copy_label(_("Press the keys..."));
      take_focus();
    });
  }
  int handle(int event) override {
    if (waits_ && event == NTK_UNFOCUS) stop();
    if (!waits_ || (event != NTK_KEYDOWN && event != NTK_SHORTCUT)) return N_Button::handle(event);
    if (Ntk::event_key() == NTK_Escape) {
      stop();
      return 1;
    }
    const Shortcut keys{.key = Ntk::event_key(), .control = Ntk::event_ctrl() != 0, .shift = Ntk::event_shift() != 0,
                        .alt = Ntk::event_alt() != 0};
    if (!fits(keys, alone_)) return 1;  // a key like Ctrl alone, or one to write with
    waits_ = false;
    pressed_(keys);
    return 1;
  }

 private:
  void stop() {
    waits_ = false;
    copy_label(shown_.c_str());
  }

  std::string shown_;
  bool alone_;
  std::function<void(Shortcut)> pressed_;
  bool waits_ = false;
};

}  // namespace

OptionsWindow::OptionsWindow(const char *title, const char *name, std::function<void()> changed)
    : N_Double_Window(kWidth, kHeight), changed_(std::move(changed)) {
  copy_label(title);
  xclass(name);
  color(N_Relief::color(RELIEF_GROUND));
  tabs_ = new N_Segmented(kEdge, kEdge, kWidth - 2 * kEdge, kKey);
  tabs_->on([this] { fill(); });
  end();
  size_range(kWidth, kHeight / 2);
  fit_to_screen(*this);
}

void OptionsWindow::show_pages(std::vector<Page> pages) {
  pages_ = std::move(pages);
  for (const Page &page : pages_) tabs_->add(page.name.c_str());
  tabs_->value(0);
  fill();
}

void OptionsWindow::fill() {
  if (page_) {
    remove(page_);
    Ntk::delete_widget(page_);  // one of its widgets may have called us
  }
  const int top = tabs_->y() + kKey + kGap;
  page_ = new N_Scroll(0, top, w(), h() - top);
  page_->type(N_Scroll::VERTICAL);
  page_->box(NTK_NO_BOX);
  y_ = top + kGap;
  pages_.at(static_cast<std::size_t>(std::max(tabs_->value(), 0))).fill();
  new N_Box(kEdge, y_, 1, kEdge);  // room below the last row
  page_->end();
  add(page_);
  resizable(page_);
  redraw();
}

void OptionsWindow::refill() {
  const int at = page_->yposition();
  fill();
  page_->scroll_to(0, at);
}

void OptionsWindow::add_heading(const char *text) {
  if (y_ > page_->y() + kGap) y_ += kGap;
  auto *box = new N_Box(kEdge, y_, kRoom, kLine);
  box->copy_label(text);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  box->labelfont(NTK_HELVETICA_BOLD);
  y_ += kLine + kGap;
}

void OptionsWindow::add_name(const char *text, int width) {
  auto *box = new N_Box(kEdge, y_, width, kKey);
  box->copy_label(text);
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
}

void OptionsWindow::add_switch(const char *text, bool &value) {
  auto *key = new N_Switch(kEdge, y_, kRoom, kKey);
  key->copy_label(text);
  key->value(value);
  key->on([this, key, &value] {
    value = key->value() != 0;
    changed_();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_menu(const char *text, const std::vector<std::string> &names, int current,
                             std::function<void(int)> chosen) {
  add_name(text, kRoom - kField - kGap);
  auto *menu = new N_Choice(kEdge + kRoom - kField, y_, kField, kKey);
  for (const std::string &line : names) menu->add(for_menu(line).c_str(), 0, nullptr);
  menu->value(current);
  menu->copy_tooltip(text);
  menu->on([this, menu, chosen = std::move(chosen)] {
    chosen(menu->value());
    changed_();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_number(const char *text, int least, int most, int step, int &value) {
  add_name(text, kRoom - kField - kGap);
  auto *spinner = new N_Spinner(kEdge + kRoom - kField, y_, kField, kKey);
  spinner->type(NTK_INT_INPUT);
  spinner->range(least, most);
  spinner->step(step);
  spinner->value(value);
  spinner->on([this, spinner, &value, least, most] {
    value = std::clamp(static_cast<int>(spinner->value()), least, most);
    changed_();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_percent(const char *text, int least, int most, int &value) {
  constexpr int kNumber = 60, kStep = 5;
  add_name(text, kRoom - kField - kGap);
  auto *number = new N_Box(kEdge + kRoom - kNumber, y_, kNumber, kKey);
  number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
  number->copy_label(percent(value).c_str());
  auto *slider = new N_Slider(kEdge + kRoom - kField, y_, kField - kNumber, kKey);
  slider->type(NTK_HOR_FILL_SLIDER);
  slider->bounds(least, most);
  slider->step(kStep);
  slider->value(value);
  slider->copy_tooltip(text);
  slider->on([this, slider, number, &value] {
    const int now = static_cast<int>(slider->value());
    if (now == value) return;
    value = now;
    number->copy_label(percent(now).c_str());
    page_->redraw();
    changed_();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_line(const char *text, const char *tip, const std::string &value,
                             std::function<void(std::string)> changed) {
  add_name(text, kRoom - kField - kGap);
  auto *line = new N_Input(kEdge + kRoom - kField, y_, kField, kKey);
  line->value(value.c_str());
  line->copy_tooltip(tip);
  line->when(NTK_WHEN_CHANGED);
  line->on([this, line, changed = std::move(changed)] {
    changed(line->value());
    changed_();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_shortcut(const char *title, const std::vector<Shortcut> &keys, const std::vector<Shortcut> &first,
                                 std::function<void(const std::vector<Shortcut> &)> take) {
  constexpr int kSmall = 76;
  const int width = kField - 2 * (kSmall + kGap) + 60, x = kEdge + kRoom - width - 2 * (kSmall + kGap);
  add_name(title, x - kEdge - kGap);
  std::string shown;
  for (const Shortcut &one : keys) shown += (shown.empty() ? "" : ", ") + text_of(one);
  auto *key = new KeyButton(x, y_, width, kKey, shown.empty() ? _("None") : shown, lone_keys_, [this, take](Shortcut pressed) {
    take({pressed});
    changed_();
    refill();
  });
  key->align(NTK_ALIGN_CENTER | NTK_ALIGN_CLIP | NTK_ALIGN_INSIDE);
  key->copy_tooltip(shown.c_str());
  auto *clear = new N_Button(x + width + kGap, y_, kSmall, kKey);
  clear->copy_label(_("Clear"));
  if (keys.empty()) clear->deactivate();
  clear->on([this, take] {
    take({});
    changed_();
    refill();
  });
  auto *reset = new N_Button(x + width + kSmall + 2 * kGap, y_, kSmall, kKey);
  reset->copy_label(_("Reset"));
  if (keys == first) reset->deactivate();
  reset->on([this, take, first] {
    take(first);
    changed_();
    refill();
  });
  y_ += kKey + kGap;
}

void OptionsWindow::add_button(const char *text, std::function<void()> pressed) {
  auto *key = new N_Button(kEdge, y_ + kGap, kField, kKey);
  key->copy_label(text);
  key->on(std::move(pressed));
  y_ += kKey + 2 * kGap;
}

}  // namespace nde
