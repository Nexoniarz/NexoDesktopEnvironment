// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The page about networks. What NetworkManager's own program can do is left to
// it: it keeps the passwords of a connection that is changed, and knows the
// files of each kind of VPN.
#include <NTK/N_Button.H>
#include <NTK/N_Native_File_Chooser.H>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

#include "i18n.hpp"
#include "network_dialogs.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr double kPatience = 90;  // for a connection to come up again

std::string in_lines(const std::vector<std::string> &parts) {
  std::string out;
  for (const std::string &part : parts) out += (out.empty() ? "" : ", ") + part;
  return out;
}

std::string speed_text(int megabits) {
  if (megabits <= 0) return {};
  // TRANSLATORS: megabits a second
  return nde::format(_("%d Mb/s"), megabits);
}

// What kind of VPN a file is for: WireGuard's have a section of their own.
const char *vpn_type(const std::string &file) {
  std::ifstream in(file);
  constexpr int kLines = 200;  // it is at the start
  std::string line;
  for (int i = 0; i < kLines && std::getline(in, line); ++i)
    if (line.find("[Interface]") != std::string::npos) return "wireguard";
  return "openvpn";
}

FixedAddress read_address(const std::string &output) {
  std::istringstream lines(output);
  FixedAddress out;
  std::string method;
  std::getline(lines, method);
  std::getline(lines, out.address);
  std::getline(lines, out.gateway);
  std::getline(lines, out.dns);
  out.fixed = method == "manual";
  out.address = out.address.substr(0, out.address.find(','));  // the form is for one
  return out;
}

}  // namespace

void SettingsWindow::fill_network() {
  add_title(_("Network"));
  if (!network_.available()) return add_text(_("NetworkManager isn't running."));
  add_text(nde::network_text(network_));
  if (network_.has_wifi()) add_wifi();
  if (!network_trouble_.empty()) add_text(network_trouble_, 3);
  add_vpns();
  add_cards();
}

void SettingsWindow::add_wifi() {
  // Once for each visit, as soon as the adapter is known.
  if (network_.wifi_on() && !std::exchange(scanned_, true)) network_.scan();
  add_switch(_("Wi-Fi"), network_.wifi_on(), [this](bool on) { network_.set_wifi(on); });
  constexpr int kMostHigh = 6 * 56;  // more scroll in their place, as the cards are below
  const std::vector<nde::ListRow> rows = networks_.rows(true);
  const int height = std::min(nde::list_height(rows), kMostHigh);
  nde::add_list(left(), y_, room(), height, rows,
                network_.wifi_on() ? _("Looking for networks…") : _("Wi-Fi is off"), list_scrolled_);
  y_ += height + kGap;
  if (!network_.wifi_on()) return;
  if (const std::string &failed = network_.failed();
      !failed.empty() && std::ranges::none_of(network_.networks(), [&](const auto &n) { return n.name == failed; }))
    add_text(nde::printable(nde::format(_("Couldn't connect to %s."), failed)));
  add_key(_("Hidden network…"), left())->on([this] {
    if (const auto login = ask_wifi_login(nullptr)) network_.join(*login);
  });
  y_ += kKey + kGap;
}

void SettingsWindow::add_vpns() {
  // TRANSLATORS: virtual private networks
  add_heading(_("VPN"));
  const std::vector<nde::ListRow> rows = vpns_.rows(true);
  if (!rows.empty()) {
    const int height = nde::list_height(rows);
    nde::add_list(left(), y_, room(), height, rows, "", 0);
    y_ += height + kGap;
  }
  N_Button *add = add_key(_("Add from a file…"), left());
  add->copy_tooltip(_("The file of a WireGuard or OpenVPN connection, as your company or provider gives it"));
  add->on([this] { import_vpn(); });
  y_ += kKey + kGap;
}

void SettingsWindow::import_vpn() {
  N_Native_File_Chooser chooser(N_Native_File_Chooser::BROWSE_FILE);
  chooser.title(_("Add a VPN"));
  // TRANSLATORS: a kind of files; what follows the tab isn't for translation
  chooser.filter(_("VPN connections\t*.{conf,ovpn}"));
  if (chooser.show() != 0 || !chooser.filename() || !shown()) return;
  const std::string file = chooser.filename();
  ask_nmcli({"connection", "import", "type", vpn_type(file), "file", file}, [this](const nde::Command::Result &result) {
    if (!result.worked) network_trouble_ = _("This file couldn't be added.") + ("\n" + nde::printable(result.errors));
  });
}

void SettingsWindow::ask_nmcli(std::vector<std::string> arguments, std::function<void(const nde::Command::Result &)> done) {
  arguments.insert(arguments.begin(), "nmcli");
  network_trouble_.clear();
  nmcli_ = std::make_unique<nde::Command>(
      arguments, nullptr,
      [this, done = std::move(done)](const nde::Command::Result &result) {
        const std::unique_ptr<nde::Command> old = std::move(nmcli_);  // `done` may start another
        done(result);
        refresh();
      },
      kPatience);
}

void SettingsWindow::change_address(const nde::NetworkCard &card) {
  // Not translated, and each value as it is.
  ask_nmcli({"--escape", "no", "--get-values", "ipv4.method,ipv4.addresses,ipv4.gateway,ipv4.dns", "connection", "show", "uuid",
             card.connection},
            [this, card](const nde::Command::Result &now) {
              if (!now.worked) {
                network_trouble_ = _("NetworkManager doesn't tell about this connection.");
                return;
              }
              const auto wanted = ask_address(nde::printable(card.interface), read_address(now.output));
              if (wanted && shown()) use_address(card, *wanted);
            });
}

void SettingsWindow::use_address(const nde::NetworkCard &card, const FixedAddress &wanted) {
  // The address before the method that needs it, and the other way round.
  std::vector<std::string> change{"connection", "modify", "uuid", card.connection};
  if (wanted.fixed)
    for (const std::string &word : {std::string("ipv4.addresses"), wanted.address, std::string("ipv4.gateway"), wanted.gateway,
                                    std::string("ipv4.method"), std::string("manual")})
      change.push_back(word);
  else
    for (const char *word : {"ipv4.method", "auto", "ipv4.gateway", "", "ipv4.addresses", ""}) change.emplace_back(word);
  for (const std::string &word : {std::string("ipv4.dns"), wanted.dns, std::string("ipv4.ignore-auto-dns"),
                                  std::string(wanted.dns.empty() ? "no" : "yes")})
    change.push_back(word);
  ask_nmcli(std::move(change), [this, card](const nde::Command::Result &changed) {
    if (!changed.worked) {
      network_trouble_ = _("The addresses couldn't be changed.") + ("\n" + nde::printable(changed.errors));
      return;
    }
    ask_nmcli({"connection", "up", "uuid", card.connection, "ifname", card.interface}, [this](const nde::Command::Result &up) {
      if (!up.worked) network_trouble_ = _("The connection doesn't work with these addresses.") + ("\n" + nde::printable(up.errors));
    });
  });
}

void SettingsWindow::add_cards() {
  for (const nde::NetworkCard &card : network_.cards()) {
    if (card.interface.empty()) continue;
    add_heading(nde::printable(card.wifi ? nde::format(_("Wi-Fi: %s"), card.interface)
                                         : nde::format(_("Cable: %s"), card.interface)));
    if (!card.wifi) {
      if (card.plugged) add_switch(_("Connected"), card.connected, [this, card](bool on) { network_.use(card, on); });
      else add_text(_("No cable is plugged in."));
    }
    add_facts({{_("Addresses"), in_lines(card.addresses)},
               {_("Router"), card.gateway},
               {_("Name servers"), in_lines(card.dns)},
               {_("Speed"), card.connected ? speed_text(card.megabits) : std::string()},
               {_("Hardware address"), card.hardware_address}});
    if (card.connection.empty()) continue;
    N_Button *change = add_key(_("Change addresses…"), left());
    if (nmcli_) change->deactivate();  // one after the other
    change->on([this, card] { change_address(card); });
    y_ += kKey + kGap;
  }
}

}  // namespace nexo
