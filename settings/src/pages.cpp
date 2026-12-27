// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The pages of the settings.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Switch.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

#include <algorithm>
#include <array>
#include <set>
#include <utility>

#include "colours.hpp"
#include "i18n.hpp"
#include "look.hpp"
#include "picture_chooser.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr int kPreviewWidth = 360;

// The screen, small.
class Preview : public N_Box {
 public:
  Preview(int x, int y, int w, int h, const nde::Wallpaper &wallpaper)
      : N_Box(x, y, w, h), wallpaper_(wallpaper) {}

 protected:
  void draw() override {
    wallpaper_.draw(x(), y(), w(), h());
    nde::round_off(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), parent()->color());
  }

 private:
  const nde::Wallpaper &wallpaper_;
};

// A desktop in that theme: its ground, a window with a few lines, the taskbar.
void draw_theme(Relief_Theme theme, int x, int y, int w, int h) {
  std::array<unsigned, RELIEF_ROLE_COUNT> roles{};
  N_Relief::roles_for(theme, N_Relief::accent(), false, roles.data());
  const auto colour = [&roles](Relief_Role role) {
    constexpr unsigned kByte = 0xff;
    const unsigned rgb = roles[role];  // black has a number of its own
    return n_rgb_color(static_cast<uchar>(rgb >> 16 & kByte), static_cast<uchar>(rgb >> 8 & kByte),
                       static_cast<uchar>(rgb & kByte));
  };
  constexpr int kBar = 10, kLineHeight = 4;
  n_rectf(x, y, w, h, colour(RELIEF_WELL));
  const int wx = x + w / 6, wy = y + h / 7, ww = w * 2 / 3, wh = h * 3 / 5;
  N_Theme::fill_rounded(wx, wy, ww, wh, 6, colour(RELIEF_LINE));
  N_Theme::fill_rounded(wx + 1, wy + 1, ww - 2, wh - 2, 5, colour(RELIEF_PLANE));
  N_Theme::fill_rounded(wx + 10, wy + 10, ww / 3.0, kLineHeight, 2, colour(RELIEF_TEXT));
  N_Theme::fill_rounded(wx + 10, wy + 20, ww / 2.0, kLineHeight, 2, colour(RELIEF_TEXT_MUTED));
  N_Theme::fill_rounded(wx + 10, wy + wh - 18, ww / 4.0, 9, 4, colour(RELIEF_ACCENT));
  N_Theme::fill_rounded(x + 6, y + h - kBar - 5, w - 12, kBar, 5, colour(RELIEF_PLANE));
}

// The slider sends each step while it moves; these are few.
constexpr int kKelvinStep = 100, kWarmest = 2000, kDaylight = 6500;  // as nexo-settingsd has them

}  // namespace

void SettingsWindow::add_title(const std::string &text) {
  constexpr int kHeight = 40;
  auto *title = new N_Box(left(), y_, room(), kHeight);
  title->copy_label(text.c_str());
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title->labelsize(N_Relief::type(RELIEF_TYPE_2XL).size);
  title->labelfont(NTK_HELVETICA_BOLD);
  y_ += kHeight + kGap;
}

void SettingsWindow::add_text(const std::string &text, int lines) {
  auto *box = new N_Box(left(), y_, room(), lines * kLine);
  box->copy_label(text.c_str());
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  box->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  y_ += lines * kLine + kGap;
}

void SettingsWindow::add_switch(const std::string &text, bool on, std::function<void(bool)> changed) {
  auto *key = new N_Switch(left(), y_, room(), kKey);
  key->copy_label(text.c_str());
  key->value(on);
  key->on([key, changed = std::move(changed)] { changed(key->value() != 0); });
  y_ += kKey + kGap;
}

void SettingsWindow::add_setting_switch(const std::string &text, const char *setting) {
  add_switch(text, settings_.on(setting), [this, setting](bool on) { settings_.set(setting, on); });
}

void SettingsWindow::add_slider(const std::string &text, Range range, int value,
                                std::function<std::string(int)> shown,
                                std::function<void(int)> moved) {
  constexpr int kNumber = 72, kHeight = 28;
  auto *name = new N_Box(left(), y_, room(), kLine);
  name->copy_label(text.c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  y_ += kLine + 4;
  auto *number = new N_Box(left() + room() - kNumber, y_, kNumber, kHeight);
  number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
  number->copy_label(shown(value).c_str());
  auto *slider = new N_Slider(left(), y_, room() - kNumber - kGap, kHeight);
  slider->type(NTK_HOR_FILL_SLIDER);
  slider->bounds(range.from, range.to);
  slider->step(range.step);
  slider->value(std::clamp(value, std::min(range.from, range.to), std::max(range.from, range.to)));
  slider->copy_tooltip(text.c_str());
  slider->on([slider, number, shown = std::move(shown), moved = std::move(moved)] {
    const int now = static_cast<int>(slider->value());
    number->copy_label(shown(now).c_str());
    number->parent()->redraw();
    moved(now);
  });
  y_ += kHeight + kGap;
}

void SettingsWindow::add_setting_slider(const std::string &text, const char *setting, Range range,
                                        std::function<std::string(int)> shown) {
  add_slider(text, range, settings_.number(setting), std::move(shown),
             [this, setting](int value) { settings_.set(setting, std::int64_t{value}); });
}

void SettingsWindow::add_menu(const std::string &text, const std::vector<std::string> &names, int current,
                              std::function<void(int)> chosen) {
  const int width = room() / 2;
  auto *name = new N_Box(left(), y_, room() - width - kGap, kKey);
  name->copy_label(text.c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  auto *menu = new N_Choice(left() + room() - width, y_, width, kKey);
  std::set<std::string> known;
  for (const std::string &original : names) {
    std::string unique = original;  // the menu puts lines with the same text into one
    for (int i = 2; !known.insert(unique).second; ++i) unique = original + " (" + std::to_string(i) + ")";
    std::string line;  // "/" would make a menu in the menu, "&" underline the next letter
    for (const char c : unique) {
      if (c == '/' || c == '\\' || c == '_') line += '\\';
      if (c == '&') line += '&';
      line += c;
    }
    menu->add(line.c_str(), 0, nullptr);
  }
  menu->value(current);
  menu->copy_tooltip(text.c_str());
  menu->on([menu, chosen = std::move(chosen)] { chosen(menu->value()); });
  y_ += kKey + kGap;
}

N_Button *SettingsWindow::add_key(const std::string &text, int x) {
  constexpr int kWidth = 170;
  auto *key = new N_Button(x, y_, kWidth, kKey);
  key->copy_label(text.c_str());
  return key;
}

bool SettingsWindow::has_settings() {
  if (settings_.available()) return true;
  add_text(_("The settings service, nexo-settingsd, doesn't answer. Is it installed?"), 2);
  return false;
}

void SettingsWindow::add_preview() {
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_xywh(x, y, width, height, screen_num());
  if (width <= 0 || height <= 0) return;
  const double scale = static_cast<double>(kPreviewWidth) / width;
  const int high = std::max(static_cast<int>(height * scale), 1);
  if (preview_style_ != style_ || preview_width_ != width || preview_.outdated()) {  // reading a picture takes its time
    preview_style_ = style_;
    preview_width_ = width;
    preview_.prepare(style_, kPreviewWidth, high, scale);
  }
  new Preview(left(), y_, kPreviewWidth, high, preview_);
  y_ += high + kGap;
}

void SettingsWindow::add_heading(const std::string &text) {
  auto *box = new N_Box(left(), y_, room(), kLine);
  box->copy_label(text.c_str());
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  box->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  y_ += kLine + 4;
}

void SettingsWindow::fill_appearance() {
  add_title(_("Appearance"));
  if (!has_settings()) return;
  const auto chosen = [this](const char *setting, const char *value) {
    return [this, setting, value] { return settings_.text(setting) == value; };
  };
  add_heading(_("Theme"));
  struct Theme {
    const char *name;
    Relief_Theme theme;
    std::string label;
  };
  const std::array<Theme, 3> themes{{{"light", RELIEF_LIGHT, _("Light")},
                                     {"dark", RELIEF_DARK, _("Dark")},
                                     // TRANSLATORS: the theme with a black ground, for OLED screens
                                     {"oled", RELIEF_OLED, _("Black")}}};
  constexpr int kCount = 3;
  const int width = std::min((room() - (kCount - 1) * kGap) / kCount, 190), height = width * 5 / 8;
  int x = left();
  for (const Theme &t : themes) {
    nde::add_choice(x, y_, width, height, t.label, chosen(nde::kTheme, t.name),
                    [theme = t.theme](int px, int py, int pw, int ph) { draw_theme(theme, px, py, pw, ph); })
        ->on([this, name = t.name] { settings_.set(nde::kTheme, std::string(name)); });
    auto *label = new N_Box(x, y_ + height + 2, width, kLine);
    label->copy_label(t.label.c_str());
    x += width + kGap;
  }
  y_ += height + kLine + 2 * kGap;

  add_heading(_("Accent colour"));
  struct Accent {
    const char *name;
    unsigned rgb;  // as in ReliefUI's light theme
    std::string label;
  };
  const std::array<Accent, 6> accents{{{"mono", 0x0F1419, _("Plain")}, {"blue", 0x1D8CF0, _("Blue")},
                                       {"signal", 0xFF5A1F, _("Orange")}, {"green", 0x00B07A, _("Green")},
                                       {"violet", 0x8B5CF6, _("Violet")}, {"rose", 0xEE2B7F, _("Rose")}}};
  constexpr int kDrop = 44;
  x = left();
  for (const Accent &a : accents) {
    nde::add_choice(x, y_, kDrop, kDrop, a.label, chosen(nde::kAccent, a.name),
                    [rgb = a.rgb](int px, int py, int pw, int ph) {
                      n_rectf(px, py, pw, ph, static_cast<N_Color>(rgb << 8));
                    })
        ->on([this, name = a.name] { settings_.set(nde::kAccent, std::string(name)); });
    x += kDrop + kGap;
  }
  y_ += kDrop + 2 * kGap;

  add_heading(_("Corners"));
  static constexpr std::array<const char *, 3> kCorners{"square", "soft", "round"};
  auto *corners = new N_Segmented(left(), y_, std::min(room(), 360), kKey);
  // TRANSLATORS: how round the corners of buttons and windows are
  for (const char *name : {_("Square"), _("Soft"), _("Round")}) corners->add(name);
  corners->value(static_cast<int>(std::ranges::find(kCorners, settings_.text(nde::kCorners)) - kCorners.begin()));
  corners->on([this, corners] {
    const auto at = static_cast<std::size_t>(corners->value());
    if (at < kCorners.size()) settings_.set(nde::kCorners, std::string(kCorners[at]));
  });
  y_ += kKey + 2 * kGap;
  add_setting_switch(_("Floating taskbar"), nde::kTaskbarFloats);
}

void SettingsWindow::fill_background() {
  add_title(_("Background"));
  if (!has_settings()) return;
  style_.picture = settings_.text(nde::kWallpaper);
  style_.fit = settings_.text(nde::kWallpaperFit);
  style_.pattern = nde::pattern_by_name(settings_.text(nde::kWallpaperPattern)).value_or(style_.pattern);
  style_.hue = nde::hue_by_name(settings_.text(nde::kWallpaperColour)).value_or(style_.hue);
  const int top = y_;
  add_preview();

  constexpr int kChooseWidth = 180;
  const int below = y_;
  const bool beside = room() >= kPreviewWidth + kGap + kChooseWidth;
  const int x = beside ? left() + kPreviewWidth + kGap : left();
  if (beside) y_ = top;
  auto *choose = new N_Button(x, y_, kChooseWidth, kKey);
  choose->copy_label(_("Choose a picture…"));
  choose->on([this] {
    const std::string file = nde::choose_picture(style_.picture);
    if (!file.empty() && shown()) settings_.set(nde::kWallpaper, file);
  });
  if (!style_.picture.empty()) {
    y_ += kKey + kGap;
    auto *none = new N_Button(x, y_, kChooseWidth, kKey);
    none->copy_label(_("Without a picture"));
    none->on([this] { settings_.set(nde::kWallpaper, std::string()); });
  }
  y_ = std::max(y_ + kKey + kGap, below);
  if (!style_.picture.empty()) {
    static constexpr std::array<const char *, 5> kFits{"fill", "fit", "center", "stretch", "tile"};
    auto *fit = new N_Segmented(left(), y_, room(), kKey);
    // TRANSLATORS: how a picture fits the screen; short, as the five are side by side
    for (const char *name : {_("Fill"), _("Show all"), _("Middle"), _("Stretch"), _("Tiles")})
      fit->add(name);
    const auto at = std::ranges::find(kFits, style_.fit) - kFits.begin();
    fit->value(static_cast<int>(at));
    fit->on([this, fit] {
      const auto chosen = static_cast<std::size_t>(fit->value());
      if (chosen < kFits.size()) settings_.set(nde::kWallpaperFit, std::string(kFits[chosen]));
    });
    y_ += kKey + kGap;
  }
  nde::add_style_choices(left(), y_, style_.pattern, style_.hue, [this] {
    settings_.set(nde::kWallpaperPattern, std::string(nde::name_of(style_.pattern)));
    settings_.set(nde::kWallpaperColour, std::string(nde::info(style_.hue).name));
    settings_.set(nde::kWallpaper, std::string());
  });
  y_ += nde::kStyleHeight + kGap;
  add_setting_switch(_("Show files on the desktop"), nde::kDesktopIcons);
}

void SettingsWindow::fill_network() {
  add_title(_("Network"));
  if (!network_.available()) return add_text(_("NetworkManager isn't running."));
  add_text(nde::network_text(network_));
  if (!network_.has_wifi()) return;
  // Once for each visit, as soon as the adapter is known.
  if (network_.wifi_on() && !std::exchange(scanned_, true)) network_.scan();
  add_switch(_("Wi-Fi"), network_.wifi_on(), [this](bool on) { network_.set_wifi(on); });
  const int height = std::max(page_group_->y() + page_group_->h() - y_ - 2 * kGap, 2 * kKey);
  nde::add_list(left(), y_, room(), height, networks_.rows(),
                network_.wifi_on() ? _("Looking for networks…") : _("Wi-Fi is off"), list_scrolled_);
}

void SettingsWindow::fill_bluetooth() {
  add_title(_("Bluetooth"));
  if (!bluetooth_.available()) return add_text(_("There is no Bluetooth adapter."));
  add_switch(_("Bluetooth"), bluetooth_.on(), [this](bool on) { bluetooth_.set_on(on); });
  const int height = std::max(page_group_->y() + page_group_->h() - y_ - 2 * kGap, 2 * kKey);
  nde::add_list(left(), y_, room(), height, nde::device_rows(bluetooth_), _("No paired devices"),
                list_scrolled_);
}

void SettingsWindow::fill_sound() {
  add_title(_("Sound"));
  const nde::Sound::State sound = sound_.state();
  if (!sound.available) add_text(_("There is no sound output."));
  else add_slider(_("Volume"), {0, 100, 1}, sound.percent,
             [](int percent) { return std::to_string(percent) + "%"; },
             [this](int percent) { sound_.set_percent(percent); });
  if (sound.available) add_switch(_("Mute"), sound.muted, [this](bool on) { sound_.set_muted(on); });
  add_microphone();
}

void SettingsWindow::fill_night_light() {
  add_title(_("Night light"));
  if (!has_settings()) return;
  add_text(_("Warmer colours in the evening are easier on the eyes."));
  add_setting_switch(_("Night light"), nde::kNightLight);
  // To the right is warmer, which are fewer kelvins.
  add_slider(_("Warmth"), {0, kDaylight - kWarmest, kKelvinStep},
             kDaylight - settings_.number(nde::kNightLightTemperature),
             // TRANSLATORS: the temperature of light, in kelvins
             [](int warmth) { return nde::format(_("%d K"), kDaylight - warmth); },
             [this](int warmth) {
               settings_.set(nde::kNightLightTemperature, std::int64_t{kDaylight - warmth});
             });
}

void SettingsWindow::fill_notifications() {
  add_title(_("Notifications"));
  if (!has_settings()) return;
  add_setting_switch(_("Do not disturb"), nde::kDoNotDisturb);
  add_text(_("Only critical notifications are shown then, such as an empty battery."), 2);
}

void SettingsWindow::fill_about() {
  add_title(_("Nexo Desktop Environment"));
  add_text(_("Made by Nexoniarz."));
  const auto line = [this](const std::string &name, const std::string &value) {
    constexpr int kNameWidth = 160;
    auto *box = new N_Box(left(), y_, kNameWidth, kLine);
    box->copy_label(name.c_str());
    box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    box->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
    auto *text = new N_Box(left() + kNameWidth, y_, room() - kNameWidth, kLine);
    text->copy_label(value.c_str());
    text->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    y_ += kLine + 4;
  };
  line(_("Version"), NEXO_SETTINGS_VERSION);
  if (Display *display = n_x11_display())
    if (const char *vendor = ServerVendor(display)) line(_("X server"), nde::printable(vendor));
  line(_("License"), "Apache-2.0");
}

}  // namespace nexo
