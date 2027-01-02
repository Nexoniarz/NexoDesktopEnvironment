// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "device_lists.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Secret_Input.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kRowHeight = 56, kIcon = 22, kField = 40, kGap = 8;
constexpr int kInset = 6;  // of a list in its card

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

// What a list lies on.
class Card : public N_Widget {
 public:
  Card(int x, int y, int w, int h) : N_Widget(x, y, w, h) {}

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE),
                          N_Relief::color(RELIEF_KEY));
  }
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

std::vector<ListRow> NetworkRows::rows(bool can_forget) {
  std::vector<ListRow> out;
  for (const WifiNetwork &n : network_.networks()) {
    ListRow row{.name = printable(n.name), .state = {}, .icon = strength_icon(n.strength),
                .lit = n.in_use, .press = [this, n] { press(n); }, .password = {}};
    if (asking_ == n.name)
      row.password = [this, name = n.name](const std::string &typed) { join(name, typed); };
    if (n.in_use)
      row.state = network_.link() == Network::Link::Connecting ? _("Connecting…") : _("Connected");
    else if (network_.failed() == n.name) row.state = _("Couldn't connect");
    else if (!n.saved.empty()) row.state = _("Saved");
    else if (n.security == Security::Open) row.state = _("Open: others can listen");
    else if (n.security == Security::Other) row.state = _("Needs more than a password");
    else row.state = _("Secured");
    if (can_forget && !n.saved.empty()) row.forget = [this, n] { network_.forget(n); };
    out.push_back(std::move(row));
  }
  return out;
}

void NetworkRows::press(const WifiNetwork &network) {
  if (network.in_use) return network_.leave();
  const bool failed = network_.failed() == network.name;
  if (network.security == Security::Other && network.saved.empty()) {
    if (more_) more_(network);
    return;
  }
  if (network.security == Security::Password && (network.saved.empty() || failed)) {
    asking_ = asking_ == network.name ? std::string() : network.name;
    return changed_();
  }
  asking_.clear();
  network_.join(network, {});
}

void NetworkRows::join(const std::string &name, const std::string &password) {
  asking_.clear();
  for (const WifiNetwork &n : network_.networks())
    if (n.name == name) network_.join(n, password);
  changed_();
}

std::vector<ListRow> VpnRows::rows(bool can_forget) {
  std::vector<ListRow> out;
  for (const Vpn &v : network_.vpns()) {
    const bool starting = starting_ && in_question_ == v.uuid;
    ListRow row{.name = printable(v.name), .state = _("Not connected"), .icon = "network-vpn-symbolic", .lit = v.on,
                .press = [this, v] { start(v); }, .password = {}};
    if (v.on) row.state = _("Connected");
    else if (starting && !question_.empty()) row.state = printable(question_);
    else if (starting || v.connecting) row.state = _("Connecting…");
    else if (failed_ == v.uuid) row.state = _("Couldn't connect");
    if (starting && !question_.empty()) {
      row.least = 1;
      row.password = [this](const std::string &typed) {
        question_.clear();
        starting_->answer(typed);
        changed_();
      };
    }
    if (can_forget) row.forget = [this, v] { network_.forget(v); };
    out.push_back(std::move(row));
  }
  return out;
}

void VpnRows::stop_asking() {
  if (question_.empty()) return;
  question_.clear();
  starting_.reset();
}

void VpnRows::start(const Vpn &vpn) {
  const bool again = starting_ && in_question_ == vpn.uuid;
  question_.clear();
  starting_.reset();
  failed_.clear();
  if (vpn.on || vpn.connecting) network_.stop(vpn);
  if (vpn.on || again) return changed_();
  in_question_ = vpn.uuid;
  constexpr double kPatience = 180;  // somebody may look for a password
  starting_ = std::make_unique<Command>(
      std::vector<std::string>{"nmcli", "--ask", "--wait", "60", "connection", "up", "uuid", vpn.uuid},
      [this](std::string &heard) {
        // A question ends its line with a colon: "Password (vpn.secrets.password): "
        const std::size_t end = heard.find_last_not_of(' ');
        if (end == std::string::npos || heard[end] != ':') return;
        const std::size_t line = heard.find_last_of('\n', end);
        question_ = heard.substr(line == std::string::npos ? 0 : line + 1, end - (line == std::string::npos ? 0 : line + 1));
        heard.clear();
        changed_();
      },
      [this, uuid = vpn.uuid](const Command::Result &result) {
        if (!result.worked) failed_ = uuid;
        question_.clear();
        starting_.reset();
        changed_();
      },
      kPatience);
  changed_();
}

std::vector<ListRow> device_rows(Bluetooth &bluetooth, bool can_forget) {
  std::vector<ListRow> out;
  for (const BluetoothDevice &d : bluetooth.devices()) {
    ListRow row{.name = printable(d.name), .state = d.blocked ? _("Blocked") : d.connected ? _("Connected") : d.connecting ? _("Connecting… Is it on?") : _("Not connected"),
                .icon = d.icon.empty() ? "bluetooth-symbolic" : d.icon + "-symbolic", .lit = d.connected,
                .press = [&bluetooth, d] { bluetooth.connect(d.path, !d.connected && !d.connecting); }, .password = {}, .spare_icon = d.icon.empty() ? "bluetooth-symbolic" : d.icon};
    // TRANSLATORS: the battery of a device; "%d%%" is a number and a percent sign
    if (d.battery >= 0) row.state += " · " + nde::format(_("Battery %d%%"), d.battery);
    if (d.weak && !d.connected) row.state += std::string(" · ") + _("Weak signal");
    if (bluetooth.failed() == d.path && !d.connected && !d.connecting) row.state = _("Couldn't connect");
    if (can_forget) row.forget = [&bluetooth, d] { bluetooth.forget(d.path); };
    out.push_back(std::move(row));
  }
  return out;
}

namespace {

// Below its network; returns the field.
N_Secret_Input *add_password(int x, int y, int w, int least, const std::function<void(const std::string &)> &use) {
  constexpr int kJoinWidth = 96, kIndent = 12;
  auto *password = new N_Secret_Input(x + kIndent, y, w - kJoinWidth - kIndent - kGap, kField);
  password->copy_tooltip(_("Password"));
  password->maximum_size(256);  // WPA has 63 letters or 64 digits at most; others may have more
  auto *join = new N_Button(x + w - kJoinWidth, y, kJoinWidth, kField);
  N_Relief::style(join, RELIEF_STYLE_PRIMARY);
  join->copy_label(_("Connect"));
  const auto go = [password, least, use] {
    if (password->size() < least) {
      password->insert_position(password->size());  // to go on, as Enter selects it all
      return;
    }
    use(password->value());
  };
  join->on(go);
  password->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  password->on(go);
  return password;
}

}  // namespace

void add_list(int x, int y, int w, int h, const std::vector<ListRow> &rows, const char *nothing,
              int scrolled) {
  if (rows.empty()) {
    auto *text = new N_Box(x, y, w, kRowHeight);
    text->copy_label(nothing);
    text->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
    return;
  }
  constexpr int kBar = 12;
  new Card(x, y, w, h);
  x += kInset;
  y += kInset;
  w -= 2 * kInset;
  h -= 2 * kInset;
  auto *scroll = new N_Scroll(x, y, w, h);
  scroll->type(N_Scroll::VERTICAL);
  scroll->box(NTK_FLAT_BOX);
  scroll->color(N_Relief::color(RELIEF_KEY));
  scroll->scrollbar_size(kBar);
  const int width = w - kBar - 4;
  int below = y;
  N_Secret_Input *password = nullptr;
  for (const ListRow &row : rows) {
    constexpr int kForget = 40;
    if (row.forget) {
      auto *forget = new N_Button(x + width - kForget, below + (kRowHeight - 4 - kForget) / 2, kForget, kForget);
      N_Relief::style(forget, RELIEF_STYLE_QUIET);
      if (N_Image *icon = first_icon({"user-trash-symbolic", "edit-delete-symbolic"}, kIcon - 4)) forget->image(icon);
      else forget->label("×");
      forget->copy_tooltip(row.forget_hint.empty() ? _("Forget") : row.forget_hint.c_str());
      forget->on(row.forget);
    }
    int taken = row.forget ? kForget + 4 : 0;  // at the end of the line
    if (row.more) {
      auto *more = new N_Button(x + width - taken - kForget, below + (kRowHeight - 4 - kForget) / 2, kForget, kForget);
      N_Relief::style(more, RELIEF_STYLE_QUIET);
      if (N_Image *icon = first_icon({"emblem-system-symbolic", "preferences-system-symbolic"}, kIcon - 4)) more->image(icon);
      else more->label("…");
      more->copy_tooltip(_("Options"));
      more->on(row.more);
      taken += kForget + 4;
    }
    auto *key = new RowKey(x, below, width - taken, row.name, row.state,
                           first_icon({row.icon.c_str(), row.spare_icon.c_str()}, kIcon), row.lit);
    if (!row.hint.empty()) key->copy_tooltip(row.hint.c_str());
    key->on(row.press);
    below += kRowHeight;
    if (!row.password) continue;
    password = add_password(x, below, width, row.least, row.password);
    below += kField + kGap;
  }
  scroll->end();
  scroll->scroll_to(0, std::clamp(scrolled, 0, std::max(below - y - h, 0)));
  if (password) password->take_focus();
}

int list_height(const std::vector<ListRow> &rows) {
  if (rows.empty()) return kRowHeight;
  int height = 2 * kInset;
  for (const ListRow &row : rows) height += kRowHeight + (row.password ? kField + kGap : 0);
  return height;
}

int list_position(const N_Group &group) {
  for (int i = 0; i < group.children(); ++i)
    if (const auto *scroll = dynamic_cast<const N_Scroll *>(group.child(i))) return scroll->yposition();
  return 0;
}

}  // namespace nde
