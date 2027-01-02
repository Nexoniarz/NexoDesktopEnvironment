// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "quick_panel.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <iterator>
#include <ctime>
#include <memory>
#include <utility>
#include <vector>

#include "colours.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kWidth = 360, kEdge = 16, kGap = 8;
constexpr int kInner = kWidth - 2 * kEdge;
constexpr int kKey = 40, kHeading = 32;
constexpr int kToggleWidth = (kInner - kGap) / 2, kToggleHeight = 84;
constexpr int kMoreWidth = 36;           // the part of a toggle that opens its page
constexpr int kIcon = 22;
constexpr int kCardEdge = 6;             // from a card to what is on it
constexpr int kCardLeft = kEdge + kCardEdge, kCardRight = kWidth - kEdge - kCardEdge;
constexpr int kNumber = 44;              // room for "100%"
constexpr int kTrack = 24;               // what of a level's line can be pressed
constexpr int kProgramName = 20, kProgramRow = 46;  // its name is above its level
constexpr int kFold = 36, kArrow = 16;   // the line that unfolds the programs
constexpr int kSliderEdge = 6;           // from a slider to what is seen of it
constexpr double kFrame = 1.0 / 60;
constexpr int kMargin = 8;               // to the screen's edge and the bar
constexpr int kListHeight = 560;
constexpr int kSlideFrom = 120;          // pixels it moves in when it opens

// On or off, with what it is about.
class Toggle : public N_Button {
 public:
  Toggle(int x, int y, const std::string &name, std::string state,
         std::initializer_list<const char *> icons, Hue hue, bool on, bool more)
      : N_Button(x, y, kToggleWidth, kToggleHeight), name_(name), state_(std::move(state)),
        more_(more) {
    N_Relief::style(this, RELIEF_STYLE_KEY);
    if (on) {
      color(static_cast<N_Color>(info(hue).rgb << 8));
      text_ = info(hue).dark_text ? NTK_BLACK : NTK_WHITE;
    }
    icon_ = first_icon(icons, kIcon, on ? text_ : 0);
    copy_tooltip(name.c_str());
  }

  bool on_more() const { return more_ && Ntk::event_x() >= x() + w() - kMoreWidth; }

 protected:
  void draw() override {
    N_Button::draw();
    const int sink = value() ? 2 : 0;
    if (icon_) icon_->draw(x() + 14, y() + 12 + sink);
    n_color(text_);
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_LABEL).size);
    constexpr N_Align kLeft = NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP;
    const int room = w() - 28;
    n_draw(shortened(name_, room).c_str(), x() + 14, y() + 38 + sink, room, 18, kLeft, nullptr, 0);
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size - 1);
    n_draw(shortened(state_, room).c_str(), x() + 14, y() + 56 + sink, room, 18, kLeft, nullptr, 0);
    if (more_) {
      n_font(NTK_HELVETICA, 18);
      n_draw("›", x() + w() - kMoreWidth, y() + 10 + sink, kMoreWidth, 24, NTK_ALIGN_CENTER, nullptr, 0);
    }
  }

 private:
  const std::string name_, state_;
  N_Image *icon_ = nullptr;
  N_Color text_ = N_Relief::color(RELIEF_TEXT);
  const bool more_;
};

// The ground of things that belong together.
class Card : public N_Group {
 public:
  Card(int x, int y, int w) : N_Group(x, y, w, 0) {
    color(N_Relief::color(RELIEF_WELL));  // sliders paint it behind themselves
    resizable(nullptr);
  }

  // A line between two parts of it.
  void part_at(int y) { parts_.push_back(y); }

  // All of it is there.
  void close(int bottom) {
    end();
    size(w(), bottom - y());
  }

 protected:
  void draw() override {
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), color());
    for (const int at : parts_) n_rectf(x() + kGap + kCardEdge, at, w() - 2 * (kGap + kCardEdge), 1, N_Relief::color(RELIEF_LINE));
    draw_children();
  }

 private:
  std::vector<int> parts_;
};

// Where the keyboard is among what is in a group, also within its cards, to find the same place
// again when everything was made anew.
std::vector<int> path_to(const N_Group &group, const N_Widget *widget) {
  std::vector<int> path;
  for (; widget && widget != &group; widget = widget->parent()) {
    if (!widget->parent()) return {};
    path.insert(path.begin(), widget->parent()->find(widget));
  }
  return path;
}

N_Widget *at_path(N_Group &group, const std::vector<int> &path) {
  N_Widget *found = &group;
  for (const int i : path) {
    N_Group *const in = found->as_group();
    if (!in || i >= in->children()) return nullptr;
    found = in->child(i);
  }
  return path.empty() ? nullptr : found;
}

// As names of icons are written; those have only letters of ASCII.
std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return text;
}

N_Button *quiet_key(int x, int y, int w, int h, const std::string &text, N_Image *icon) {
  auto *key = new N_Button(x, y, w, h);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  key->labelcolor(N_Relief::color(RELIEF_TEXT));
  if (icon) {
    key->image(icon);
    key->copy_tooltip(text.c_str());
  } else {
    key->copy_label(text.c_str());
  }
  return key;
}

}  // namespace

QuickPanel::QuickPanel(Sources &sources, Host host)
    : N_Popover(kWidth, 600), sources_(sources), host_(std::move(host)),
      networks_(sources.network, [this] { fill(); },
                [this](const WifiNetwork &) {
                  if (host_.open_settings) host_.open_settings("network");
                }),
      vpns_(sources.network, [this] { fill(); }) {
  copy_label(_("Quick settings"));
  end();
  resizable(nullptr);
}

QuickPanel::~QuickPanel() { Ntk::remove_timeout(on_slide, this); }

void QuickPanel::toggle(N_Widget &anchor, const Rect &area, Side edge) {
  if (shown()) return close();
  area_ = {area.x + kMargin, area.y + kMargin, area.w - 2 * kMargin, area.h - 2 * kMargin};
  at_top_ = edge == Side::Top;
  from_left_ = edge == Side::Left;
  page_ = Page::Main;
  stop_asking();
  scrolled_ = 0;
  sources_.brightness.refresh();
  fill();
  popup(&anchor);
  target_x_ = from_left_ ? area_.x : area_.x + area_.w - kWidth;
  // On a monitor beside this one it would be seen while it is outside, and over
  // a bar at that edge.
  bool still = N_Relief::reduced_motion() || edge == Side::Left || edge == Side::Right;
  for (int i = 0; i < Ntk::screen_count(); ++i) {
    Rect other;
    Ntk::screen_xywh(other.x, other.y, other.w, other.h, i);
    still = still || other.x >= area_.x + area_.w;
  }
  position(target_x_ + (still ? 0 : kSlideFrom), top());
  if (!still) Ntk::add_timeout(kFrame, on_slide, this);
}

void QuickPanel::on_slide(void *self) { static_cast<QuickPanel *>(self)->slide(); }

void QuickPanel::slide() {
  const int rest = x() - target_x_;
  if (rest <= 0 || !shown()) return;
  constexpr double kPart = 0.65;  // of the way that is left after each frame
  position(target_x_ + static_cast<int>(rest * kPart), y());
  Ntk::repeat_timeout(kFrame, on_slide, this);
}

void QuickPanel::hide() {
  Ntk::remove_timeout(on_slide, this);
  stop_asking();
  N_Popover::hide();
}

bool QuickPanel::asking() const { return networks_.asking() || vpns_.asking(); }

void QuickPanel::stop_asking() {
  networks_.stop_asking();
  vpns_.stop_asking();
}

void QuickPanel::refresh() {
  if (!shown()) return;
  // Not under the user's fingers: a held slider, or a password half typed.
  if (Ntk::pushed() || asking()) {
    fill_later_ = true;
    return;
  }
  fill();
}

int QuickPanel::handle(int event) {
  if (event == NTK_KEYBOARD && Ntk::event_key() == NTK_Escape && page_ != Page::Main) {
    stop_asking();
    show_page(Page::Main);
    return 1;
  }
  const int used = N_Popover::handle(event);
  if (event == NTK_RELEASE && fill_later_ && !asking() && shown()) fill();
  return used;
}

void QuickPanel::show_page(Page page) {
  page_ = page;
  scrolled_ = 0;
  if (page == Page::Networks) sources_.network.scan();
  fill();
}

void QuickPanel::fill() {
  fill_later_ = false;
  const std::vector<int> focus = path_to(*this, Ntk::focus());
  if (children() > 0) scrolled_ = list_position(*this);
  // Later: one of them may have called us.
  while (children() > 0) {
    N_Widget *old = child(children() - 1);
    remove(old);
    Ntk::delete_widget(old);
  }
  N_Group *before = N_Group::current();
  begin();
  switch (page_) {
    case Page::Main: fill_main(); break;
    case Page::Networks: fill_networks(); break;
    case Page::Devices: fill_devices(); break;
  }
  end();
  N_Group::current(before);
  if (N_Widget *again = asking() ? nullptr : at_path(*this, focus)) again->take_focus();
  redraw();
}

void QuickPanel::fit(int height) {
  height = std::min(height, area_.h);
  if (height == h()) return;
  if (shown()) resize(x(), at_top_ ? area_.y : area_.y + area_.h - height, kWidth, height);
  else size(kWidth, height);
}

void QuickPanel::fill_main() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local)) {
    char text[80];
    auto *clock = new N_Box(kEdge, kEdge, kInner, 56);
    if (std::strftime(text, sizeof text, "%H:%M", &local) > 0) clock->copy_label(text);
    clock->labelsize(48);
    auto *date = new N_Box(kEdge, kEdge + 60, kInner, 24);
    // TRANSLATORS: a date for strftime(3), such as "Sunday, December 27"
    if (std::strftime(text, sizeof text, _("%A, %B %e"), &local) > 0) date->copy_label(text);
    clock->labelcolor(N_Relief::color(RELIEF_TEXT));
    date->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
    for (N_Box *b : {clock, date}) b->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  }

  int count = 0;
  constexpr int kTop = kEdge + 100;
  const auto place = [&count] {
    const int i = count++;
    return std::pair{kEdge + i % 2 * (kToggleWidth + kGap), kTop + i / 2 * (kToggleHeight + kGap)};
  };
  const auto on_or_off = [](bool on) { return std::string(on ? _("On") : _("Off")); };
  const Network &network = sources_.network;
  if (network.available()) {
    const auto [x, y] = place();
    const bool wifi = network.has_wifi(), on = wifi ? network.wifi_on() : network.link() == Network::Link::Wired;
    const std::string icon = network_icon(network);
    auto *key = new Toggle(x, y, wifi ? _("Wi-Fi") : _("Network"),
                           wifi && !on ? on_or_off(false) : network_text(network),
                           {icon.c_str(), "network-wireless-symbolic"}, Hue::Blue, on, wifi);
    key->on([this, key, wifi, on] {
      if (!wifi) {
        if (host_.open_settings) host_.open_settings("network");
      } else if (key->on_more() || Ntk::event_button() == NTK_RIGHT_MOUSE) {
        show_page(Page::Networks);
      } else {
        sources_.network.set_wifi(!on);
      }
    });
  }
  if (sources_.bluetooth.available()) {
    const auto [x, y] = place();
    const bool on = sources_.bluetooth.on();
    const std::vector<BluetoothDevice> devices = sources_.bluetooth.devices();
    const std::string state = on && !devices.empty() && devices[0].connected
                                  ? printable(devices[0].name) : on_or_off(on);
    auto *key = new Toggle(x, y, _("Bluetooth"), state,
                           {on ? "bluetooth-active-symbolic" : "bluetooth-disabled-symbolic",
                            "bluetooth-symbolic"}, Hue::Violet, on, true);
    key->on([this, key, on] {
      if (key->on_more() || Ntk::event_button() == NTK_RIGHT_MOUSE) show_page(Page::Devices);
      else sources_.bluetooth.set_on(!on);
    });
  }
  if (sources_.settings.available()) {
    const auto add = [&](const char *setting, const std::string &name,
                         std::initializer_list<const char *> icons, Hue hue) {
      const auto [x, y] = place();
      const bool on = sources_.settings.on(setting);
      auto *key = new Toggle(x, y, name, on_or_off(on), icons, hue, on, false);
      key->on([this, setting, on] { sources_.settings.set(setting, !on); });
    };
    add(kNightLight, _("Night light"), {"night-light-symbolic", "weather-clear-night-symbolic"},
        Hue::Amber);
    add(kDoNotDisturb, _("Do not disturb"),
        {"notifications-disabled-symbolic", "notification-disabled-symbolic"}, Hue::Rose);
  }
  int below = add_sliders(kTop + (count + 1) / 2 * (kToggleHeight + kGap));
  below = add_batteries(below);
  fit(below + kKey + kEdge);
  add_footer();
}

void QuickPanel::add_level(const Level &level) {
  N_Button *key = quiet_key(kCardLeft, level.y + (level.h - kKey) / 2, kKey, kKey, level.name, level.icon);
  if (level.press) key->on(level.press);
  else key->deactivate();
  const bool named = level.h > kKey;  // with a line of letters above the level
  const int left = kCardLeft + kKey + kGap / 2;
  const int line = named ? kProgramName : level.h;
  if (named) {
    const int room = kCardRight - left - kSliderEdge - kNumber - kGap;
    auto *text = new N_Box(left + kSliderEdge, level.y, room, line);
    n_font(text->labelfont(), text->labelsize());
    text->copy_label(shortened(level.name, room).c_str());
    text->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    text->labelcolor(N_Relief::color(level.quiet ? RELIEF_TEXT_MUTED : RELIEF_TEXT));
  }
  auto *number = new N_Box(kCardRight - kSliderEdge - kNumber, level.y, kNumber, line);
  number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
  number->labelcolor(N_Relief::color(level.quiet ? RELIEF_TEXT_MUTED : RELIEF_TEXT_SECONDARY));
  const auto show = [number](int percent) {
    number->copy_label((std::to_string(percent) + "%").c_str());
  };
  show(level.percent);
  const int right = named ? kCardRight : number->x();
  auto *slider = new N_Slider(left, named ? level.y + line : level.y + (level.h - kTrack) / 2, right - left, kTrack);
  slider->type(NTK_HOR_FILL_SLIDER);
  slider->bounds(0, 100);
  slider->step(1);
  slider->value(std::min(level.percent, 100));
  slider->copy_tooltip(level.name.c_str());
  slider->on([this, slider, show, moved = level.moved] {
    show(static_cast<int>(slider->value()));
    moved(static_cast<int>(slider->value()));
    redraw();
  });
}

void QuickPanel::add_outputs(int y) {
  const std::vector<Sound::Device> outputs = sources_.sound.state().outputs;
  const auto used = std::ranges::find_if(outputs, &Sound::Device::in_use);
  N_Button *key = quiet_key(kCardLeft, y, kCardRight - kCardLeft, kFold, "", nullptr);
  const int left = kKey + kGap / 2 + kSliderEdge;
  auto *name = new N_Box(kCardLeft + left, y, kCardRight - kCardLeft - left - kKey, kFold);
  n_font(name->labelfont(), name->labelsize());
  name->copy_label(shortened(used == outputs.end() ? _("Choose where it plays") : printable(used->name), name->w()).c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  name->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  auto *arrow = new N_Box(kCardRight - kKey, y, kKey, kFold);
  arrow->image(first_icon({"pan-down-symbolic", "go-down-symbolic"}, kArrow));
  key->copy_tooltip(_("Where the sound plays"));
  key->on([this, key, outputs] {
    Menu menu;
    for (const Sound::Device &output : outputs)
      menu.add_check(printable(output.name), output.in_use, [this, id = output.id] { sources_.sound.use_output(id); });
    menu.show_at(*key);
  });
}

int QuickPanel::add_programs(int y) {
  constexpr std::size_t kMost = 5;  // the panel has to fit on the screen; all are in the settings
  const std::vector<Sound::Program> programs = sources_.sound.state().programs;
  if (programs.empty()) return y;
  auto *card = new Card(kEdge, y, kInner);
  N_Button *fold = quiet_key(kCardLeft, y + kCardEdge, kCardRight - kCardLeft, kFold, _("Programs that play"), nullptr);
  fold->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  auto *arrow = new N_Box(kCardRight - kKey, y + kCardEdge, kKey, kFold);
  arrow->image(first_icon({programs_open_ ? "pan-up-symbolic" : "pan-down-symbolic", programs_open_ ? "go-up-symbolic" : "go-down-symbolic"}, kArrow));
  fold->on([this] {
    programs_open_ = !programs_open_;
    show_page(Page::Main);
  });
  y += kCardEdge + kFold;
  for (std::size_t i = 0; programs_open_ && i < std::min(programs.size(), kMost); ++i) {
    const Sound::Program &p = programs[i];
    std::string name = printable(p.name);
    if (!p.title.empty()) name += " · " + printable(p.title);
    // TRANSLATORS: %s is a program, and what it plays
    if (p.muted) name = nde::format(_("%s (muted)"), name);
    N_Image *icon = p.muted ? first_icon({"audio-volume-muted-symbolic"}, kIcon) : find_icon(p.icon, kIcon);
    if (!icon) icon = find_icon(lower(p.name), kIcon);  // most icons have the name of the program
    if (!icon) icon = first_icon({"audio-volume-high-symbolic"}, kIcon);
    add_level({.y = y + kGap / 2, .h = kProgramRow, .name = name, .icon = icon, .percent = p.percent, .quiet = p.muted,
               .press = [this, id = p.id, muted = p.muted] { sources_.sound.set_program_muted(id, !muted); },
               .moved = [this, id = p.id](int percent) { sources_.sound.set_program_percent(id, percent); }});
    y += kProgramRow + kGap / 2;
  }
  y += kCardEdge;
  card->close(y);
  return y + kGap;
}

int QuickPanel::add_sliders(int y) {
  const Sound::State sound = sources_.sound.state();
  const Sound::Microphone mic = sound.microphone;
  if (!sound.available && !mic.available && !sources_.brightness.available()) return y;
  auto *card = new Card(kEdge, y, kInner);
  y += kCardEdge;
  if (sound.available) {
    add_level({.y = y, .h = kKey, .name = sound.muted ? _("Sound (muted)") : _("Sound"), .icon = find_icon(sound_icon(sound), kIcon),
               .percent = sound.percent, .quiet = sound.muted,
               .press = [this] { sources_.sound.set_muted(!sources_.sound.state().muted); },
               .moved = [this](int percent) { sources_.sound.set_percent(percent); }});
    y += kKey;
    if (sound.outputs.size() > 1) {
      add_outputs(y);
      y += kFold;
      if (mic.available || sources_.brightness.available()) card->part_at(y);
    }
  }
  if (mic.available) {
    N_Image *icon = first_icon({mic.muted ? "microphone-disabled-symbolic" : "audio-input-microphone-symbolic",
                                mic.muted ? "microphone-sensitivity-muted-symbolic" : "microphone-sensitivity-high-symbolic",
                                "audio-input-microphone-symbolic"},
                               kIcon, mic.muted || mic.users.empty() ? 0 : N_Relief::color(RELIEF_DANGER));
    add_level({.y = y, .h = kKey, .name = mic.muted ? _("Microphone (muted)") : _("Microphone"), .icon = icon, .percent = mic.percent,
               .quiet = mic.muted,
               .press = [this] { sources_.sound.set_microphone_muted(!sources_.sound.state().microphone.muted); },
               .moved = [this](int percent) { sources_.sound.set_microphone_percent(percent); }});
    y += kKey;
  }
  if (sources_.brightness.available()) {
    add_level({.y = y, .h = kKey, .name = _("Brightness"),
               .icon = first_icon({"display-brightness-symbolic", "brightness-display-symbolic"}, kIcon),
               .percent = sources_.brightness.percent(), .quiet = false, .press = nullptr,
               .moved = [this](int percent) { sources_.brightness.set_percent(percent); }});
    y += kKey;
  }
  y += kCardEdge;
  card->close(y);
  return add_programs(y + kGap);
}

int QuickPanel::add_batteries(int y) {
  constexpr int kLine = 32, kState = 110, kMost = 5;
  int count = 0;
  for (const Battery &battery : sources_.batteries.all()) {
    if (++count > kMost) break;
    auto *icon = new N_Box(kEdge, y, kKey, kLine);
    for (const char *name : battery_icons(battery))
      if (!icon->image()) icon->image(first_icon({name}, kIcon));
    auto *name = new N_Box(kEdge + kKey + kGap, y, kInner - kKey - kGap - kState, kLine);
    name->copy_label(battery_name(battery).c_str());
    name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    auto *percent = new N_Box(kWidth - kEdge - kState, y, kState, kLine);
    percent->copy_label(battery_text(battery).c_str());
    percent->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
    name->labelcolor(N_Relief::color(RELIEF_TEXT));
    percent->labelcolor(N_Relief::color(battery.low ? RELIEF_DANGER : RELIEF_TEXT_SECONDARY));
    y += kLine;
  }
  return count ? y + kGap : y;
}

void QuickPanel::add_footer() {
  const int y = h() - kEdge - kKey;
  if (host_.open_settings) {
    N_Button *all = quiet_key(kEdge, y, kInner - kKey - kGap, kKey, _("All settings"), nullptr);
    all->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    all->on([this] {
      close();
      host_.open_settings("");
    });
  }
  N_Button *power = quiet_key(kWidth - kEdge - kKey, y, kKey, kKey, _("Power"),
                              find_icon("system-shutdown-symbolic", 20));
  power->on([this, power] {
    Menu menu;
    host_.add_power(menu);
    menu.show_at(*power);
  });
}

int QuickPanel::add_title(const std::string &text) {
  N_Button *back = quiet_key(kEdge - 8, kEdge, kKey, kKey, _("Back"), nullptr);
  back->copy_label("‹");
  back->copy_tooltip(_("Back"));
  back->labelsize(24);
  back->on([this] {
    stop_asking();
    show_page(Page::Main);
  });
  auto *title = new N_Box(kEdge + kKey, kEdge, kInner - kKey, kKey);
  title->copy_label(text.c_str());
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title->labelsize(22);
  title->labelcolor(N_Relief::color(RELIEF_TEXT));
  return kEdge + kKey + kGap;
}

void QuickPanel::fill_networks() {
  fit(kListHeight);
  const int top = add_title(_("Wi-Fi"));
  add_footer();
  std::vector<ListRow> rows = networks_.rows();
  std::ranges::move(vpns_.rows(), std::back_inserter(rows));
  add_list(kEdge - 8, top, kInner + 16, h() - top - kEdge - kKey - kGap, rows,
           sources_.network.wifi_on() ? _("Looking for networks…") : _("Wi-Fi is off"), scrolled_);
}

void QuickPanel::fill_devices() {
  fit(kListHeight);
  const int top = add_title(_("Bluetooth"));
  add_footer();
  add_list(kEdge - 8, top, kInner + 16, h() - top - kEdge - kKey - kGap,
           device_rows(sources_.bluetooth), _("No paired devices"), scrolled_);
}

}  // namespace nde
