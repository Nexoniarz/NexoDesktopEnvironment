// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages about what is plugged into the computer.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

#include "display_map.hpp"
#include "look.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "keyboard_layouts.hpp"
#include "text.hpp"
#include "wallpaper_list.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr int kSecondsToSay = 15;

// How full a battery is.
class Meter : public N_Widget {
 public:
  Meter(int x, int y, int w, int h, const nde::Battery &battery)
      : N_Widget(x, y, w, h), percent_(battery.percent), low_(battery.low) {}

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), nde::corner_of(h()), N_Relief::color(RELIEF_LINE));
    constexpr double kWhole = 100;
    if (percent_ > 0)
      N_Theme::fill_rounded(x(), y(), std::max(w() * percent_ / kWhole, static_cast<double>(h())), h(), nde::corner_of(h()),
                            N_Relief::color(low_ ? RELIEF_DANGER : RELIEF_ACCENT));
  }

 private:
  const int percent_;
  const bool low_;
};

std::string rate_text(const nde::DisplayMode &mode) {
  std::array<char, 32> number{};
  constexpr double kMilli = 1000;
  const int length = std::snprintf(number.data(), number.size(), "%.2f", mode.millihertz / kMilli);
  if (length < 0) return {};
  // TRANSLATORS: how often a monitor shows a new picture, such as "59.94 Hz"
  return nde::format(_("%s Hz"), std::string(number.data()));
}

std::string together(const std::vector<std::string> &names) {
  std::string out;
  for (const std::string &name : names) out += (out.empty() ? "" : ", ") + nde::printable(name);
  return out;
}

}  // namespace

void SettingsWindow::look_at_displays() {
  std::vector<nde::Display> now = displays_.read();
  std::string seen = nde::displays_text(now);
  if (seen == displays_seen_) return;
  displays_seen_ = std::move(seen);
  wanted_ = std::move(now);
  const auto main = std::ranges::find(wanted_, true, &nde::Display::primary);
  display_ = main == wanted_.end() ? 0 : static_cast<std::size_t>(main - wanted_.begin());
}

void SettingsWindow::fill_displays() {
  add_title(_("Displays"));
  if (seconds_left_ > 0) return ask_about_displays();
  look_at_displays();
  if (wanted_.empty()) return add_text(_("The X server doesn't tell about any display."));

  constexpr int kMapHeight = 220;
  new DisplayMap(left(), y_, room(), kMapHeight, wanted_, display_,
                 {.chosen = [this](std::size_t i) {
                    display_ = i;
                    refresh();
                  },
                  .moved = [this](std::size_t i, int x, int y) {
                    display_ = i;
                    wanted_[i].x = x;
                    wanted_[i].y = y;
                    nde::attach(wanted_, i);
                    nde::settle(wanted_);
                    refresh();
                  }});
  y_ += kMapHeight + kGap;
  if (wanted_.size() > 1) {
    auto *which = new N_Segmented(left(), y_, room(), kKey);
    for (const nde::Display &d : wanted_) which->add(nde::printable(d.name).c_str());
    which->value(static_cast<int>(display_));
    which->on([this, which] {
      const auto i = static_cast<std::size_t>(which->value());
      if (i >= wanted_.size()) return;
      display_ = i;
      refresh();
    });
    y_ += kKey + kGap;
  }
  add_display_choices(wanted_[display_]);

  add_display_keys();
  if (wanted_[display_].on) add_colour_profile(wanted_[display_].name);
}

void SettingsWindow::add_display_keys() {
  if (refused_) add_text(_("The X server refuses this."));
  if (nde::displays_text(wanted_) == displays_seen_) return;
  add_key(_("Apply"), left())->on([this] { try_displays(); });
  add_key(_("Undo"), left() + 170 + kGap)->on([this] {
    displays_seen_.clear();
    refused_ = false;
    refresh();
  });
  y_ += kKey + kGap;
}

void SettingsWindow::add_display_choices(nde::Display &d) {
  // Its size changes: the others come along.
  const auto changed = [this] {
    for (std::size_t i = 0; i < wanted_.size(); ++i)
      if (i != display_) nde::attach(wanted_, i);
    nde::settle(wanted_);
    refused_ = false;
    refresh();
  };
  if (wanted_.size() > 1) {
    const auto lit = std::ranges::count(wanted_, true, &nde::Display::on);
    if (!d.on || lit > 1)
      add_switch(_("Use this display"), d.on, [this, &d, changed](bool on) {
        d.on = on;
        if (on) nde::attach(wanted_, display_);
        if (!on && std::exchange(d.primary, false))
          std::ranges::find(wanted_, true, &nde::Display::on)->primary = true;
        changed();
      });
    if (d.on && !d.primary)
      add_switch(_("Main display"), false, [this, &d, changed](bool) {
        for (nde::Display &other : wanted_) other.primary = false;
        d.primary = true;
        changed();
      });
  }
  if (!d.on) return;

  std::vector<nde::DisplayMode> sizes, rates;  // one of each size, and all of this size
  for (const nde::DisplayMode &m : d.modes) {
    if (std::ranges::none_of(sizes, [&](const auto &s) { return s.width == m.width && s.height == m.height; }))
      sizes.push_back(m);
    if (m.width == d.mode.width && m.height == d.mode.height) rates.push_back(m);
  }
  std::vector<std::string> names;
  int current = -1;
  for (const nde::DisplayMode &m : sizes) {
    if (m.width == d.mode.width && m.height == d.mode.height) current = static_cast<int>(names.size());
    names.push_back(std::to_string(m.width) + " × " + std::to_string(m.height));
  }
  add_menu(_("Resolution"), names, current, [&d, sizes, changed](int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= sizes.size()) return;
    d.mode = sizes[static_cast<std::size_t>(i)];
    changed();
  });
  names.clear();
  current = -1;
  for (const nde::DisplayMode &m : rates) {
    if (m == d.mode) current = static_cast<int>(names.size());
    names.push_back(rate_text(m));
  }
  add_menu(_("Refresh rate"), names, current, [&d, rates, changed](int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= rates.size()) return;
    d.mode = rates[static_cast<std::size_t>(i)];
    changed();
  });
  constexpr int kQuarter = 90;
  add_menu(_("Rotation"), {_("Not turned"), _("To the left"), _("Upside down"), _("To the right")},
           d.turn / kQuarter, [&d, changed](int i) {
             d.turn = std::clamp(i, 0, 3) * kQuarter;
             changed();
           });
  static constexpr std::array<int, 9> kScales{100, 125, 150, 175, 200, 225, 250, 300, 350};
  names.clear();
  for (const int scale : kScales) names.push_back(std::to_string(scale) + "%");
  const auto scale = std::ranges::find(kScales, d.scale);
  add_menu(_("Scale"), names, scale == kScales.end() ? -1 : static_cast<int>(scale - kScales.begin()), [&d, changed](int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= kScales.size()) return;
    d.scale = kScales[static_cast<std::size_t>(i)];
    changed();
  });
  if (std::ranges::any_of(wanted_, [&](const nde::Display &o) { return o.on && o.scale != d.scale; }))
    add_text(_("Programs draw for the largest scale, and it is made smaller on the other displays."));
  else if (d.scale != kScales.front())
    add_text(_("Programs that don't notice the change need to be started again."));
}

void SettingsWindow::add_colour_profile(const std::string &monitor) {
  if (!settings_.available()) return;
  if (!std::exchange(colour_profiles_read_, true)) colour_profiles_ = nde::find_colour_profiles();
  add_heading(_("Colours"));
  const auto used = nde::read_monitor_files(settings_.text(nde::kColourProfiles));
  const auto own = used.find(monitor);
  std::vector<std::string> names{_("No profile")};
  int current = own == used.end() ? 0 : -1;
  for (const nde::FoundProfile &profile : colour_profiles_) {
    if (own != used.end() && own->second == profile.file) current = static_cast<int>(names.size());
    names.push_back(nde::printable(profile.name));
  }
  add_menu(_("Colour profile"), names, current, [this, monitor](int i) {
    if (i < 0 || static_cast<std::size_t>(i) > colour_profiles_.size()) return;
    use_colour_profile(monitor, i == 0 ? std::string() : colour_profiles_[static_cast<std::size_t>(i) - 1].file.string());
  });
  if (profile_refused_) add_text(_("This isn't the colour profile of a monitor, or it is damaged."));
  N_Button *add = add_key(_("Add from a file…"), left());
  add->copy_tooltip(_("An ICC profile (.icc or .icm), from the maker of the display or a program that measures it"));
  add->on([this, monitor] { add_profile_file(monitor); });
  y_ += kKey + kGap;
}

void SettingsWindow::use_colour_profile(const std::string &monitor, const std::string &file) {
  auto used = nde::read_monitor_files(settings_.text(nde::kColourProfiles));
  used[monitor] = file;  // "" isn't written
  settings_.set(nde::kColourProfiles, nde::monitor_files_text(used));
  profile_refused_ = false;
  refresh();
}

void SettingsWindow::add_profile_file(const std::string &monitor) {
  nde::FileQuestion question;
  question.title = _("Add a colour profile");
  question.filters = {{_("Colour profiles"), {"*.icc", "*.icm"}}};
  ask_for_file(std::move(question), [this, monitor](const std::string &file) { keep_profile(monitor, file); });
}

void SettingsWindow::keep_profile(const std::string &monitor, const std::string &file) {
  const std::filesystem::path kept = nde::keep_colour_profile(file);
  if (kept.empty()) {
    profile_refused_ = true;
    return refresh();
  }
  colour_profiles_ = nde::find_colour_profiles();
  use_colour_profile(monitor, kept.string());
}

void SettingsWindow::try_displays() {
  before_ = displays_.read();
  refused_ = !displays_.apply(wanted_);
  if (!refused_) {
    seconds_left_ = kSecondsToSay;
    Ntk::remove_timeout(on_second, this);
    Ntk::add_timeout(1, on_second, this);
  }
  refresh();
}

void SettingsWindow::ask_about_displays() {
  add_text(_("Is everything fine like this?"));
  add_text(nde::format(ngettext("The displays go back to what they were in %d second.",
                                "The displays go back to what they were in %d seconds.",
                                static_cast<unsigned long>(seconds_left_)),
                       seconds_left_));
  add_key(_("Keep it"), left())->on([this] { keep_displays(true); });
  add_key(_("Go back"), left() + 170 + kGap)->on([this] { keep_displays(false); });
  y_ += kKey + kGap;
}

void SettingsWindow::on_second(void *self) {
  auto *const window = static_cast<SettingsWindow *>(self);
  if (--window->seconds_left_ <= 0) return window->keep_displays(false);
  Ntk::repeat_timeout(1, on_second, self);
  window->refresh();
}

void SettingsWindow::keep_displays(bool keep) {
  Ntk::remove_timeout(on_second, this);
  seconds_left_ = 0;
  if (keep) settings_.set(nde::kDisplays, nde::displays_text(displays_.read()));
  else displays_.apply(before_);
  displays_seen_.clear();
  refresh();
}

void SettingsWindow::fill_mouse() {
  add_title(_("Mouse and touchpad"));
  if (!has_settings()) return;
  constexpr int kMiddle = 100;
  add_setting_slider(_("Speed of the pointer"), nde::kMouseSpeed, {0, 2 * kMiddle, 5}, [](int speed) {
    return (speed > kMiddle ? "+" : "") + std::to_string(speed - kMiddle);
  });
  add_setting_switch(_("Faster movements go further"), nde::kMouseAcceleration);
  add_setting_switch(_("Left-handed: swap the buttons"), nde::kMouseLeftHanded);
  add_setting_switch(_("The wheel moves the page, not the view"), nde::kMouseNaturalScrolling);
  add_heading(_("Touchpad"));
  add_setting_switch(_("A tap is a click"), nde::kTouchpadTapping);
  add_setting_switch(_("The page follows the fingers"), nde::kTouchpadNaturalScrolling);
}

void SettingsWindow::fill_keyboard() {
  add_title(_("Keyboard"));
  if (!has_settings()) return;
  static const std::vector<nde::KeyboardLayout> kLayouts = nde::keyboard_layouts();
  const std::string layout = settings_.text(nde::kKeyboardLayout);
  std::vector<std::string> names{_("As the system has it")};
  int current = layout.empty() ? 0 : -1;
  for (const nde::KeyboardLayout &l : kLayouts) {
    if (l.id == layout) current = static_cast<int>(names.size());
    names.push_back(l.name);
  }
  add_menu(_("Layout"), names, current, [this](int i) {
    if (i < 0 || static_cast<std::size_t>(i) > kLayouts.size()) return;
    settings_.set(nde::kKeyboardLayout, i == 0 ? std::string() : kLayouts[static_cast<std::size_t>(i) - 1].id);
  });
  if (layout.empty()) add_text(_("Going back to the system's layout takes a new login."));
  add_heading(_("A key that is held down"));
  add_setting_slider(_("Repeats after"), nde::kKeyRepeatDelay, {150, 1500, 50},
                     // TRANSLATORS: milliseconds
                     [](int ms) { return nde::format(_("%d ms"), ms); });
  add_setting_slider(_("Letters a second"), nde::kKeyRepeatRate, {5, 80, 1},
                     [](int rate) { return std::to_string(rate); });
  add_heading(_("Try it here"));
  new N_Input(left(), y_, room(), kKey);
  y_ += kKey + kGap;
}

void SettingsWindow::fill_devices() {
  add_title(_("Devices"));
  add_heading(_("Batteries"));
  const std::vector<nde::Battery> batteries = batteries_.all();
  if (batteries.empty()) add_text(_("No device tells about its battery."));
  for (const nde::Battery &battery : batteries) {
    constexpr int kIcon = 24, kText = 130, kBar = 6, kRow = 52, kIndent = 40;
    auto *icon = new N_Box(left(), y_, kIcon, kRow - kGap);
    for (const char *name : nde::battery_icons(battery))
      if (!icon->image()) icon->image(nde::find_icon(name, kIcon));
    auto *name = new N_Box(left() + kIndent, y_, room() - kIndent - kText, kLine);
    name->copy_label(nde::battery_name(battery).c_str());
    name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    auto *text = new N_Box(left() + room() - kText, y_, kText, kLine);
    text->copy_label(nde::battery_text(battery).c_str());
    text->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
    new Meter(left() + kIndent, y_ + kLine + kBar, room() - kIndent, kBar, battery);
    y_ += kRow;
  }
  y_ += kGap;
  add_heading(_("In use now"));
  const nde::Sound::Microphone mic = sound_.state().microphone;
  add_text(mic.users.empty() ? std::string(_("Nobody uses the microphone."))
                             : nde::format(_("Uses the microphone: %s"), together(mic.users)));
  if (camera_.available())
    add_text(camera_.users().empty() ? std::string(_("Nobody uses the camera."))
                                     : nde::format(_("Uses the camera: %s"), together(camera_.users())));
  else add_text(_("There is no camera."));
  add_text(_("Whether a program looks at the screen can't be told: X11 has no record of it."));
}

}  // namespace nexo
