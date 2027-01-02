// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "network_dialogs.hpp"

#include <NTK/N_Choice.H>
#include <NTK/N_Input.H>
#include <NTK/N_Secret_Input.H>
#include <arpa/inet.h>

#include <charconv>
#include <filesystem>
#include <string_view>
#include <system_error>

#include "form.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr const char *kProgram = "nexo-settings";

std::string trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t";
  const auto from = text.find_first_not_of(kSpace);
  if (from == std::string_view::npos) return {};
  return std::string(text.substr(from, text.find_last_not_of(kSpace) - from + 1));
}

// "a, b c" as "a,b,c"; nullopt if one of them isn't an address.
std::optional<std::string> address_list(std::string_view text) {
  std::string out;
  constexpr std::string_view kBetween = ", \t;";
  while (true) {
    const auto from = text.find_first_not_of(kBetween);
    if (from == std::string_view::npos) return out;
    text.remove_prefix(from);
    const std::string one(text.substr(0, text.find_first_of(kBetween)));
    if (!good_ip(one)) return std::nullopt;
    out += (out.empty() ? "" : ",") + one;
    text.remove_prefix(one.size());
  }
}

// "" if there is nothing against it.
std::string wrong_with(const nde::WifiLogin &login) {
  using enum nde::WifiLogin::Kind;
  constexpr std::size_t kLongestName = 32, kLeast = 8, kMost = 64;  // of Wi-Fi and of WPA
  if (login.name.empty() || login.name.size() > kLongestName) return _("The name of a network has 1 to 32 letters.");
  if (login.kind == Password && (login.password.size() < kLeast || login.password.size() > kMost))
    return _("The password has at least 8 letters.");
  if (login.kind == Sae && login.password.empty()) return _("The password is missing.");
  if (login.kind != Company) return {};
  if (login.user.empty()) return _("The user is missing.");
  std::error_code error;
  if (login.trust == nde::WifiLogin::Trust::File &&
      (!login.authority.starts_with('/') || !std::filesystem::is_regular_file(login.authority, error)))
    return _("There is no such file with a certificate.");
  return {};
}

}  // namespace

bool good_ip(const std::string &text) {
  in_addr address{};
  return inet_pton(AF_INET, text.c_str(), &address) == 1;
}

bool good_address(const std::string &text) {
  const auto slash = text.find('/');
  if (slash == std::string::npos || !good_ip(text.substr(0, slash))) return false;
  constexpr int kBits = 32;
  int bits = 0;
  const char *const end = text.data() + text.size();
  const auto [rest, error] = std::from_chars(text.data() + slash + 1, end, bits);
  return error == std::errc() && rest == end && bits >= 1 && bits <= kBits;
}

std::optional<nde::WifiLogin> ask_wifi_login(const nde::WifiNetwork *known) {
  using Login = nde::WifiLogin;
  N_Group::current(nullptr);
  nde::Form form(known ? _("Connect to a network") : _("Connect to a hidden network"), kProgram);
  auto *name = form.add<N_Input>(_("Network"));
  auto *kind = form.add<N_Choice>(_("Security"));
  // TRANSLATORS: kinds of security of a Wi-Fi network; the last is WPA Enterprise, as in companies and universities
  for (const char *one : std::initializer_list<const char *>{_("None"), "WPA2", "WPA3", _("User and password (Enterprise)")}) kind->add(one);
  auto *user = form.add<N_Input>(_("User"));
  auto *password = form.add<N_Secret_Input>(_("Password"));
  auto *method = form.add<N_Choice>(_("Method"));
  for (const char *one : {"PEAP, MSCHAPv2", "TTLS, PAP"}) method->add(one);
  auto *trust = form.add<N_Choice>(_("Trust the server"));
  // TRANSLATORS: whose certificates say that the server is the right one
  for (const char *one : {_("With the system's certificates"), _("With a certificate file"), _("Always (not safe)")}) trust->add(one);
  auto *file = form.add<N_Input>(_("Certificate file"));
  auto *server = form.add<N_Input>(_("Server's name"));
  server->copy_tooltip(_("Such as radius.example.org. Without it any server with a good certificate is trusted."));
  form.add_hint(_("The password is kept by NetworkManager."));
  method->value(0);
  trust->value(0);
  kind->value(static_cast<int>(known ? Login::Kind::Company : Login::Kind::Password));
  if (known) {
    // Its name may be any bytes; what is shown isn't what is used.
    name->value(nde::printable(known->name).c_str());
    name->deactivate();
    kind->deactivate();
  }
  const auto kind_now = [kind] { return static_cast<Login::Kind>(kind->value()); };
  const auto enable = [](N_Widget *field, bool on) { on ? field->activate() : field->deactivate(); };
  const auto fit = [=] {
    const bool company = kind_now() == Login::Kind::Company;
    enable(password, kind_now() != Login::Kind::Open);
    for (N_Widget *field : {static_cast<N_Widget *>(user), static_cast<N_Widget *>(method), static_cast<N_Widget *>(trust)}) enable(field, company);
    enable(file, company && trust->value() == static_cast<int>(Login::Trust::File));
    enable(server, company && trust->value() != static_cast<int>(Login::Trust::Nobody));
  };
  kind->on(fit);
  trust->on(fit);
  fit();
  (known ? user : name)->take_focus();
  Login out;
  if (!form.run(_("Connect"), [&] {
        out = {.name = known ? known->name : name->value(), .hidden = !known, .kind = kind_now(), .password = password->value(),
               .user = trimmed(user->value()), .ttls = method->value() == 1, .trust = static_cast<Login::Trust>(trust->value()),
               .authority = trimmed(file->value()), .server = trimmed(server->value())};
        const std::string wrong = wrong_with(out);
        form.hint(wrong);
        return wrong.empty();
      }))
    return std::nullopt;
  return out;
}

std::optional<FixedAddress> ask_address(const std::string &title, FixedAddress now) {
  N_Group::current(nullptr);
  nde::Form form(_("Addresses"), kProgram);
  form.add_text(title);
  auto *kind = form.add<N_Choice>(_("Address"));
  for (const char *one : {_("From the network"), _("Fixed")}) kind->add(one);
  kind->value(now.fixed ? 1 : 0);
  auto *address = form.add<N_Input>(_("Address/bits"));
  address->value(now.address.c_str());
  // TRANSLATORS: an address and how many of its bits are those of the network
  address->copy_tooltip(_("Such as 192.168.1.50/24"));
  auto *gateway = form.add<N_Input>(_("Router"));
  gateway->value(now.gateway.c_str());
  auto *dns = form.add<N_Input>(_("Name servers"));
  dns->value(now.dns.c_str());
  form.add_hint(_("Several name servers have commas between them; empty: those of the network."));
  const auto fit = [=] {
    for (N_Input *field : {address, gateway}) kind->value() == 1 ? field->activate() : field->deactivate();
  };
  kind->on(fit);
  fit();
  FixedAddress out;
  if (!form.run(_("Use"), [&] {
        out = {.fixed = kind->value() == 1, .address = trimmed(address->value()), .gateway = trimmed(gateway->value()), .dns = {}};
        const auto servers = address_list(dns->value());
        if (out.fixed && !good_address(out.address)) form.hint(_("The address has to look like 192.168.1.50/24."));
        else if (out.fixed && !out.gateway.empty() && !good_ip(out.gateway)) form.hint(_("The router's address is wrong."));
        else if (!servers) form.hint(_("One of the name servers is wrong."));
        else {
          out.dns = *servers;
          return true;
        }
        return false;
      }))
    return std::nullopt;
  if (!out.fixed) out.address = out.gateway = {};
  return out;
}

}  // namespace nexo
