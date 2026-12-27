// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "quick_panel.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Icon.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Secret_Input.H>
#include <NTK/N_Slider.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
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
constexpr int kRowHeight = 56, kIcon = 22;
constexpr double kFrame = 1.0 / 60;
constexpr int kSlideFrom = 120;          // pixels it moves in when it opens

// The colour is for symbolic icons; 0 is that of text.
N_Image *first_icon(std::initializer_list<const char *> names, int size, N_Color colour = 0) {
  for (const char *name : names)
    if (N_Image *icon = N_Icon::get(name, size, colour)) return icon;
  return nullptr;
}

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

// A network or a device in a list.
struct QuickPanel::Row {
  std::string name, state;
  std::string icon;
  bool lit = false;
  std::function<void()> press;
  bool asks = false;  // for a password, below it
};

namespace {

class RowKey : public N_Button {
 public:
  RowKey(int x, int y, int w, std::string name, std::string state, N_Image *icon, bool lit)
      : N_Button(x, y, w, kRowHeight - 4), name_(std::move(name)), state_(std::move(state)),
        icon_(icon), lit_(lit) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
    copy_tooltip(name_.c_str());
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_KEY));
    N_Button::draw();
    const int sink = value() ? 2 : 0;
    if (icon_) icon_->draw(x() + 12, y() + (h() - icon_->h()) / 2 + sink);
    constexpr N_Align kLeft = NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP;
    const int left = x() + 12 + kIcon + 14, room = x() + w() - left - 10;
    const int size = N_Relief::type(RELIEF_TYPE_LABEL).size;
    n_font(lit_ ? NTK_HELVETICA_BOLD : NTK_HELVETICA, size);
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(shortened(name_, room).c_str(), left, y() + 7 + sink, room, 18, kLeft, nullptr, 0);
    n_font(NTK_HELVETICA, size - 1);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    n_draw(shortened(state_, room).c_str(), left, y() + 26 + sink, room, 18, kLeft, nullptr, 0);
  }

 private:
  const std::string name_, state_;
  N_Image *icon_;
  const bool lit_;
};

const char *strength_icon(int percent) {
  // The steps that NetworkManager's own programs have.
  if (percent > 80) return "network-wireless-signal-excellent-symbolic";
  if (percent > 55) return "network-wireless-signal-good-symbolic";
  if (percent > 30) return "network-wireless-signal-ok-symbolic";
  if (percent > 5) return "network-wireless-signal-weak-symbolic";
  return "network-wireless-signal-none-symbolic";
}

}  // namespace

std::string network_icon(const Network &network) {
  switch (network.link()) {
    case Network::Link::Wired: return "network-wired-symbolic";
    case Network::Link::Wifi: return strength_icon(network.strength());
    case Network::Link::Connecting: return "network-wireless-acquiring-symbolic";
    case Network::Link::Off: break;
  }
  if (network.has_wifi())
    return network.wifi_on() ? "network-wireless-offline-symbolic" : "network-wireless-disabled-symbolic";
  return "network-wired-disconnected-symbolic";
}

std::string sound_icon(const Sound::State &sound) {
  if (sound.muted || sound.percent == 0) return "audio-volume-muted-symbolic";
  if (sound.percent <= 33) return "audio-volume-low-symbolic";
  if (sound.percent <= 66) return "audio-volume-medium-symbolic";
  return "audio-volume-high-symbolic";
}

std::string network_text(const Network &network) {
  switch (network.link()) {
    case Network::Link::Wired: return _("Connected by cable");
    case Network::Link::Wifi: return printable(network.wifi_name());
    case Network::Link::Connecting: return _("Connecting…");
    case Network::Link::Off: break;
  }
  return _("Not connected");
}

QuickPanel::QuickPanel(Sources &sources, Host host)
    : N_Popover(kWidth, 600), sources_(sources), host_(std::move(host)) {
  copy_label(_("Quick settings"));
  end();
  resizable(nullptr);
}

QuickPanel::~QuickPanel() { Ntk::remove_timeout(on_slide, this); }

void QuickPanel::toggle(N_Widget &anchor) {
  if (shown()) return close();
  int x = 0, y = 0, width = 0, height = 0;
  const int screen = anchor.top_window()->screen_num();
  Ntk::screen_work_area(x, y, width, height, screen);
  size(kWidth, height);
  page_ = Page::Main;
  asking_.clear();
  scrolled_ = 0;
  sources_.brightness.refresh();
  fill();
  popup(&anchor);
  target_x_ = x + width - kWidth;
  // On a monitor to the right it would be seen while it is outside.
  int right_x = 0, right_y = 0, right_w = 0, right_h = 0;
  bool neighbour = false;
  for (int i = 0; i < Ntk::screen_count(); ++i) {
    Ntk::screen_xywh(right_x, right_y, right_w, right_h, i);
    neighbour = neighbour || right_x >= x + width;
  }
  const bool still = neighbour || N_Relief::reduced_motion();
  position(target_x_ + (still ? 0 : kSlideFrom), y);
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
  asking_.clear();
  N_Popover::hide();
}

void QuickPanel::refresh() {
  if (!shown()) return;
  // Not under the user's fingers: a held slider, or a password half typed.
  if (Ntk::pushed() || !asking_.empty()) {
    fill_later_ = true;
    return;
  }
  fill();
}

int QuickPanel::handle(int event) {
  if (event == NTK_KEYBOARD && Ntk::event_key() == NTK_Escape && page_ != Page::Main) {
    asking_.clear();
    show_page(Page::Main);
    return 1;
  }
  const int used = N_Popover::handle(event);
  if (event == NTK_RELEASE && fill_later_ && asking_.empty() && shown()) fill();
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
  const int focus = Ntk::focus() && Ntk::focus()->parent() == this ? find(Ntk::focus()) : -1;
  if (children() > 0)
    if (const auto *scroll = dynamic_cast<N_Scroll *>(child(children() - 1)))
      scrolled_ = scroll->yposition();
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
  if (asking_.empty() && focus >= 0 && focus < children()) child(focus)->take_focus();
  redraw();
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
  add_sliders(kTop + (count + 1) / 2 * (kToggleHeight + kGap) + kGap);
  add_footer();
}

void QuickPanel::add_sliders(int y) {
  const auto add = [&](const std::string &name, N_Image *icon, int value,
                       std::function<void()> press, std::function<void(int)> moved) {
    N_Button *key = quiet_key(kEdge, y, kKey, kKey, name, icon);
    if (press) key->on(std::move(press));
    else key->deactivate();
    auto *number = new N_Box(kWidth - kEdge - 44, y, 44, kKey);
    number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
    number->labelcolor(N_Relief::color(RELIEF_TEXT));
    const auto show = [number](int percent) {
      number->copy_label((std::to_string(percent) + "%").c_str());
    };
    show(value);
    auto *slider = new N_Slider(kEdge + kKey + kGap, y + 6, kInner - kKey - kGap - 52, kKey - 12);
    slider->type(NTK_HOR_FILL_SLIDER);
    slider->bounds(0, 100);
    slider->step(1);
    slider->value(std::min(value, 100));
    slider->copy_tooltip(name.c_str());
    slider->on([this, slider, show, moved = std::move(moved)] {
      show(static_cast<int>(slider->value()));
      moved(static_cast<int>(slider->value()));
      redraw();
    });
    y += kKey + kGap;
  };
  const Sound::State sound = sources_.sound.state();
  if (sound.available)
    add(sound.muted ? _("Sound (muted)") : _("Sound"), find_icon(sound_icon(sound), kIcon), sound.percent,
        [this] { sources_.sound.set_muted(!sources_.sound.state().muted); },
        [this](int percent) { sources_.sound.set_percent(percent); });
  if (sources_.brightness.available())
    add(_("Brightness"), first_icon({"display-brightness-symbolic", "brightness-display-symbolic"}, kIcon),
        sources_.brightness.percent(), nullptr,
        [this](int percent) { sources_.brightness.set_percent(percent); });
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
    asking_.clear();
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
  const Network &network = sources_.network;
  const int top = add_title(_("Wi-Fi"));
  std::vector<Row> rows;
  for (const WifiNetwork &n : network.networks()) {
    Row row{.name = printable(n.name), .state = {}, .icon = strength_icon(n.strength), .lit = n.in_use,
            .press = [this, n] { press_network(n); }, .asks = asking_ == n.name};
    if (n.in_use)
      row.state = network.link() == Network::Link::Connecting ? _("Connecting…") : _("Connected");
    else if (network.failed() == n.name) row.state = _("Couldn't connect");
    else if (!n.saved.empty()) row.state = _("Saved");
    else if (n.security == Security::Open) row.state = _("Open: others can listen");
    else if (n.security == Security::Other) row.state = _("Needs more than a password");
    else row.state = _("Secured");
    rows.push_back(std::move(row));
  }
  if (rows.empty()) {
    auto *nothing = new N_Box(kEdge, top, kInner, kRowHeight);
    nothing->copy_label(network.wifi_on() ? _("Looking for networks…") : _("Wi-Fi is off"));
    nothing->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  }
  add_footer();
  add_rows(top, rows);
}

void QuickPanel::fill_devices() {
  const int top = add_title(_("Bluetooth"));
  std::vector<Row> rows;
  for (const BluetoothDevice &d : sources_.bluetooth.devices()) {
    Row row{.name = printable(d.name), .state = d.connected ? _("Connected") : _("Not connected"),
            .icon = d.icon.empty() ? "bluetooth-symbolic" : d.icon, .lit = d.connected,
            .press = [this, d] { sources_.bluetooth.connect(d.path, !d.connected); }, .asks = false};
    // TRANSLATORS: the battery of a device; "%d%%" is a number and a percent sign
    if (d.battery >= 0) row.state += " · " + format(_("Battery %d%%"), d.battery);
    if (sources_.bluetooth.failed() == d.path && !d.connected) row.state = _("Couldn't connect");
    rows.push_back(std::move(row));
  }
  if (rows.empty()) {
    auto *nothing = new N_Box(kEdge, top, kInner, kRowHeight);
    nothing->copy_label(_("No paired devices"));
    nothing->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  }
  add_footer();
  add_rows(top, rows);
}

void QuickPanel::add_rows(int top, const std::vector<Row> &rows) {
  constexpr int kBar = 12;
  auto *scroll = new N_Scroll(kEdge - 8, top, kInner + 16, h() - top - kEdge - kKey - kGap);
  scroll->type(N_Scroll::VERTICAL);
  scroll->box(NTK_FLAT_BOX);
  scroll->color(N_Relief::color(RELIEF_KEY));
  scroll->scrollbar_size(kBar);
  const int width = kInner + 16 - kBar - 4;
  int y = top;
  N_Secret_Input *password = nullptr;
  for (const Row &row : rows) {
    auto *key = new RowKey(scroll->x(), y, width, row.name, row.state,
                           first_icon({row.icon.c_str(), "network-wireless-symbolic"}, kIcon), row.lit);
    key->on(row.press);
    y += kRowHeight;
    if (!row.asks) continue;
    constexpr int kJoinWidth = 96;
    password = new N_Secret_Input(scroll->x() + 12, y, width - kJoinWidth - 12 - kGap, kKey);
    password->copy_tooltip(_("Password"));
    password->maximum_size(64);  // WPA's most: 63 letters, or 64 digits of a key
    auto *join = new N_Button(scroll->x() + width - kJoinWidth, y, kJoinWidth, kKey);
    N_Relief::style(join, RELIEF_STYLE_PRIMARY);
    join->copy_label(_("Connect"));
    const auto go = [this, password] {
      constexpr int kLeast = 8;  // WPA's fewest; WPA3 would take less, but nobody does
      if (password->size() < kLeast) {
        password->insert_position(password->size());  // to go on, as Enter selects it all
        return;
      }
      const std::string typed = password->value();
      const std::string name = std::exchange(asking_, {});
      for (const WifiNetwork &n : sources_.network.networks())
        if (n.name == name) sources_.network.join(n, typed);
      fill();
    };
    join->on(go);
    password->when(NTK_WHEN_ENTER_KEY_ALWAYS);
    password->on(go);
    y += kKey + kGap;
  }
  scroll->end();
  const int most = std::max(y - top - scroll->h(), 0);
  scroll->scroll_to(0, std::clamp(scrolled_, 0, most));
  if (password) password->take_focus();
}

void QuickPanel::press_network(const WifiNetwork &network) {
  if (network.in_use) return sources_.network.leave();
  const bool failed = sources_.network.failed() == network.name;
  if (network.security == Security::Other && network.saved.empty()) {
    if (host_.open_settings) host_.open_settings("network");
    return;
  }
  if (network.security == Security::Password && (network.saved.empty() || failed)) {
    asking_ = asking_ == network.name ? std::string() : network.name;
    return fill();
  }
  asking_.clear();
  sources_.network.join(network, {});
}

}  // namespace nde
