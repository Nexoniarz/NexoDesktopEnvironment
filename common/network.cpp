// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "network.hpp"

#include <algorithm>
#include <utility>

namespace nde {

namespace {

constexpr const char *kService = "org.freedesktop.NetworkManager";
constexpr const char *kPath = "/org/freedesktop/NetworkManager";
constexpr const char *kDevice = "org.freedesktop.NetworkManager.Device";
constexpr const char *kWireless = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr const char *kCable = "org.freedesktop.NetworkManager.Device.Wired";
constexpr const char *kPoint = "org.freedesktop.NetworkManager.AccessPoint";
constexpr const char *kActive = "org.freedesktop.NetworkManager.Connection.Active";
constexpr const char *kConnection = "org.freedesktop.NetworkManager.Settings.Connection";
constexpr const char *kWifiType = "802-11-wireless";

bool is_vpn(const std::string &type) { return type == "vpn" || type == "wireguard"; }

// From NetworkManager's nm-dbus-interface.h
constexpr std::int64_t kStateActivated = 100, kStateFailed = 120;
constexpr std::int64_t kNeedsPrivacy = 0x1;                       // NM80211ApFlags
constexpr std::int64_t kKeyPsk = 0x100, kKey8021x = 0x200, kKeySae = 0x400;
constexpr std::int64_t kKeyEap192 = 0x2000;
constexpr std::int64_t kActivating = 1, kActivated = 2;           // NMActiveConnectionState

void open_dict(DBusMessageIter *array, const char *key, DBusMessageIter *entry) {
  dbus_message_iter_open_container(array, DBUS_TYPE_DICT_ENTRY, nullptr, entry);
  dbus_message_iter_append_basic(entry, DBUS_TYPE_STRING, &key);
}

void add_text(DBusMessageIter *dict, const char *key, const char *value) {
  DBusMessageIter entry, variant;
  open_dict(dict, key, &entry);
  dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &variant);
  dbus_message_iter_append_basic(&variant, DBUS_TYPE_STRING, &value);
  dbus_message_iter_close_container(&entry, &variant);
  dbus_message_iter_close_container(dict, &entry);
}

// The settings of a new connection: only what NetworkManager can't guess.
void add_connection(DBusMessageIter *it, const WifiNetwork &network, const std::string &password) {
  DBusMessageIter all, group, settings;
  dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sa{sv}}", &all);
  if (network.security == Security::Password) {
    open_dict(&all, "802-11-wireless-security", &group);
    dbus_message_iter_open_container(&group, DBUS_TYPE_ARRAY, "{sv}", &settings);
    add_text(&settings, "key-mgmt", network.sae ? "sae" : "wpa-psk");
    add_text(&settings, "psk", password.c_str());
    dbus_message_iter_close_container(&group, &settings);
    dbus_message_iter_close_container(&all, &group);
  }
  dbus_message_iter_close_container(it, &all);
}

void add_variant(DBusMessageIter *dict, const char *key, const char *type, const std::function<void(DBusMessageIter *)> &fill) {
  DBusMessageIter entry, variant;
  open_dict(dict, key, &entry);
  dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, type, &variant);
  fill(&variant);
  dbus_message_iter_close_container(&entry, &variant);
  dbus_message_iter_close_container(dict, &entry);
}

void add_flag(DBusMessageIter *dict, const char *key, bool on) {
  add_variant(dict, key, "b", [on](DBusMessageIter *variant) {
    const dbus_bool_t value = on;
    dbus_message_iter_append_basic(variant, DBUS_TYPE_BOOLEAN, &value);
  });
}

void add_bytes(DBusMessageIter *dict, const char *key, const std::string &bytes) {
  add_variant(dict, key, "ay", [&bytes](DBusMessageIter *variant) {
    DBusMessageIter array;
    dbus_message_iter_open_container(variant, DBUS_TYPE_ARRAY, "y", &array);
    const char *data = bytes.data();
    dbus_message_iter_append_fixed_array(&array, DBUS_TYPE_BYTE, &data, static_cast<int>(bytes.size()));
    dbus_message_iter_close_container(variant, &array);
  });
}

void add_texts(DBusMessageIter *dict, const char *key, const char *one) {
  add_variant(dict, key, "as", [one](DBusMessageIter *variant) {
    DBusMessageIter array;
    dbus_message_iter_open_container(variant, DBUS_TYPE_ARRAY, "s", &array);
    dbus_message_iter_append_basic(&array, DBUS_TYPE_STRING, &one);
    dbus_message_iter_close_container(variant, &array);
  });
}

// NetworkManager's settings "802-1x", see nm-settings-dbus(5).
void add_company(DBusMessageIter *settings, const WifiLogin &login) {
  add_texts(settings, "eap", login.ttls ? "ttls" : "peap");
  add_text(settings, "phase2-auth", login.ttls ? "pap" : "mschapv2");
  add_text(settings, "identity", login.user.c_str());
  add_text(settings, "password", login.password.c_str());
  if (login.trust == WifiLogin::Trust::System) add_flag(settings, "system-ca-certs", true);
  if (login.trust == WifiLogin::Trust::File) add_bytes(settings, "ca-cert", "file://" + login.authority + '\0');
  if (!login.server.empty()) add_text(settings, "domain-suffix-match", login.server.c_str());
}

void add_login(DBusMessageIter *it, const WifiLogin &login) {
  DBusMessageIter all;
  dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sa{sv}}", &all);
  const auto group = [&all](const char *name, const std::function<void(DBusMessageIter *)> &fill) {
    DBusMessageIter entry, settings;
    open_dict(&all, name, &entry);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_ARRAY, "{sv}", &settings);
    fill(&settings);
    dbus_message_iter_close_container(&entry, &settings);
    dbus_message_iter_close_container(&all, &entry);
  };
  using enum WifiLogin::Kind;
  group(kWifiType, [&](DBusMessageIter *settings) {
    add_bytes(settings, "ssid", login.name);
    if (login.hidden) add_flag(settings, "hidden", true);
  });
  if (login.kind != Open)
    group("802-11-wireless-security", [&](DBusMessageIter *settings) {
      add_text(settings, "key-mgmt", login.kind == Company ? "wpa-eap" : login.kind == Sae ? "sae" : "wpa-psk");
      if (login.kind != Company) add_text(settings, "psk", login.password.c_str());
    });
  if (login.kind == Company) group("802-1x", [&](DBusMessageIter *settings) { add_company(settings, login); });
  dbus_message_iter_close_container(it, &all);
}

void add_path(DBusMessageIter *it, const std::string &path) {
  const char *text = path.empty() ? "/" : path.c_str();
  dbus_message_iter_append_basic(it, DBUS_TYPE_OBJECT_PATH, &text);
}

}  // namespace

Network::Network(std::function<void()> changed)
    : changed_(std::move(changed)),
      tree_(kService, "/org/freedesktop",
            {.changed = [this] { refresh(); },
             .now = [this](const std::string &path, const std::string &interface,
                           const std::string &name, const Value &value) {
               const auto *state = std::get_if<std::int64_t>(&value);
               if (state && path == wifi_ && interface == kDevice && name == "State")
                 on_device_state(*state);
             }}) {}

bool Network::available() const { return tree_.find(kPath, kService) != nullptr; }

bool Network::wifi_on() const {
  const Properties *manager = tree_.find(kPath, kService);
  return manager && get<bool>(*manager, "WirelessEnabled");
}

void Network::refresh() {
  wifi_.clear();
  for (const auto &[path, interfaces] : tree_.all()) {
    if (wifi_.empty() && interfaces.contains(kWireless)) wifi_ = path;
    if (interfaces.contains(kConnection)) ask_name(path);
  }
  std::erase_if(saved_, [this](const auto &s) { return !tree_.find(s.first, kConnection); });
  std::erase_if(asked_, [this](const auto &s) { return !tree_.find(s, kConnection); });
  changed_();
}

// Which network a saved connection is for.
void Network::ask_name(const std::string &connection) {
  if (!asked_.insert(connection).second) return;
  tree_.bus()->call(
      method_call(kService, connection, kConnection, "GetSettings"),
      [this, connection](DBusMessage *answer) {
        DBusMessageIter it, groups;
        if (!answer || !dbus_message_iter_init(answer, &it) ||
            dbus_message_iter_get_arg_type(&it) != DBUS_TYPE_ARRAY)
          return;
        for (dbus_message_iter_recurse(&it, &groups);
             dbus_message_iter_get_arg_type(&groups) == DBUS_TYPE_DICT_ENTRY;
             dbus_message_iter_next(&groups)) {
          DBusMessageIter group;
          dbus_message_iter_recurse(&groups, &group);
          const std::string which = read_string(&group);
          if (!dbus_message_iter_next(&group) || (which != kWifiType && which != "connection")) continue;
          Saved &saved = saved_[connection];
          read_dict(&group, [&](const std::string &name, DBusMessageIter *value) {
            const Value read = read_value(value);
            const auto *text = std::get_if<std::string>(&read);
            if (!text) return;
            if (which == kWifiType) {
              if (name == "ssid") saved.ssid = *text;
            } else if (name == "id") {
              saved.name = *text;
            } else if (name == "uuid") {
              saved.uuid = *text;
            } else if (name == "type") {
              saved.type = *text;
            }
          });
        }
        changed_();
      });
}

Network::Link Network::link() const {
  const Properties *manager = tree_.find(kPath, kService);
  if (!manager) return Link::Off;
  // Several may be up, such as a VPN; NetworkManager says which one leads outside.
  for (const char *which : {"PrimaryConnection", "ActivatingConnection"}) {
    const Properties *active = tree_.find(get<std::string>(*manager, which), kActive);
    if (!active) continue;
    const std::int64_t state = get<std::int64_t>(*active, "State");
    if (state == kActivating) return Link::Connecting;
    // The way out may be a VPN, which is over one of the two.
    const bool vpn = is_vpn(get<std::string>(*active, "Type"));
    if (state == kActivated)
      return get<std::string>(*active, "Type") == kWifiType || (vpn && !wifi_name().empty()) ? Link::Wifi : Link::Wired;
  }
  return Link::Off;
}

std::string Network::wifi_name() const {
  const Properties *wireless = tree_.find(wifi_, kWireless);
  if (!wireless) return {};
  const Properties *point = tree_.find(get<std::string>(*wireless, "ActiveAccessPoint"), kPoint);
  return point ? get<std::string>(*point, "Ssid") : std::string();
}

int Network::strength() const {
  const Properties *wireless = tree_.find(wifi_, kWireless);
  if (!wireless) return 0;
  const Properties *point = tree_.find(get<std::string>(*wireless, "ActiveAccessPoint"), kPoint);
  return point ? static_cast<int>(get<std::int64_t>(*point, "Strength")) : 0;
}

std::vector<WifiNetwork> Network::networks() const {
  std::vector<WifiNetwork> out;
  const Properties *wireless = tree_.find(wifi_, kWireless);
  if (!wireless || !wifi_on()) return out;
  const std::string in_use = wifi_name();
  for (const std::string &path : get<std::vector<std::string>>(*wireless, "AccessPoints")) {
    const Properties *point = tree_.find(path, kPoint);
    if (!point) continue;
    WifiNetwork n;
    n.name = get<std::string>(*point, "Ssid");
    if (n.name.empty()) continue;  // a hidden one
    n.point = path;
    n.strength = static_cast<int>(std::clamp<std::int64_t>(get<std::int64_t>(*point, "Strength"), 0, 100));
    const std::int64_t keys =
        get<std::int64_t>(*point, "WpaFlags") | get<std::int64_t>(*point, "RsnFlags");
    if (keys & (kKeyPsk | kKeySae)) n.security = Security::Password;
    else if (keys & (kKey8021x | kKeyEap192)) n.security = Security::Other;
    else if (get<std::int64_t>(*point, "Flags") & kNeedsPrivacy) n.security = Security::Other;  // WEP
    n.sae = !(keys & kKeyPsk);
    n.in_use = n.name == in_use;
    for (const auto &[connection, saved] : saved_)
      if (saved.ssid == n.name) n.saved = connection;
    const auto same = std::ranges::find(out, n.name, &WifiNetwork::name);
    if (same == out.end()) out.push_back(std::move(n));
    else if (same->strength < n.strength) *same = std::move(n);
  }
  std::ranges::sort(out, [](const WifiNetwork &a, const WifiNetwork &b) {
    if (a.in_use != b.in_use) return a.in_use;
    if (a.saved.empty() != b.saved.empty()) return b.saved.empty();
    if (a.strength != b.strength) return a.strength > b.strength;
    return a.name < b.name;
  });
  return out;
}

void Network::set_wifi(bool on) {
  if (tree_.bus()) tree_.bus()->send(set_property(kService, kPath, kService, "WirelessEnabled", on));
}

void Network::scan() {
  if (!tree_.bus() || wifi_.empty()) return;
  Message m = method_call(kService, wifi_, kWireless, "RequestScan");
  if (!m) return;
  DBusMessageIter it, options;
  dbus_message_iter_init_append(m.get(), &it);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &options);
  dbus_message_iter_close_container(&it, &options);
  tree_.bus()->call(std::move(m), [](DBusMessage *) {});  // refused when the last one was just now
}

void Network::join(const WifiNetwork &network, const std::string &password) {
  if (!tree_.bus() || wifi_.empty()) return;
  joining_ = network.name;
  failed_.clear();
  added_.clear();
  const bool is_new = network.saved.empty() || !password.empty();
  Message m = method_call(kService, kPath, kService,
                          is_new ? "AddAndActivateConnection" : "ActivateConnection");
  if (!m) return;
  // A new password takes the place of the saved one.
  if (is_new && !network.saved.empty())
    tree_.bus()->send(method_call(kService, network.saved, kConnection, "Delete"));
  DBusMessageIter it;
  dbus_message_iter_init_append(m.get(), &it);
  if (is_new) add_connection(&it, network, password);
  else add_path(&it, network.saved);
  add_path(&it, wifi_);
  add_path(&it, network.point);
  tree_.bus()->call(std::move(m), [this, is_new, name = network.name](DBusMessage *answer) {
    if (joining_ != name) return;
    DBusMessageIter result;
    if (!answer) {
      failed_ = std::exchange(joining_, {});
    } else if (is_new && dbus_message_iter_init(answer, &result)) {
      added_ = read_string(&result);
    }
    changed_();
  });
}

void Network::join(const WifiLogin &login) {
  if (!tree_.bus() || wifi_.empty()) return;
  joining_ = login.name;
  failed_.clear();
  added_.clear();
  Message m = method_call(kService, kPath, kService, "AddAndActivateConnection");
  if (!m) return;
  std::string point;
  for (const WifiNetwork &n : networks())
    if (n.name == login.name) point = n.point;
  for (const auto &[connection, saved] : saved_)
    if (saved.ssid == login.name) tree_.bus()->send(method_call(kService, connection, kConnection, "Delete"));
  DBusMessageIter it;
  dbus_message_iter_init_append(m.get(), &it);
  add_login(&it, login);
  add_path(&it, wifi_);
  add_path(&it, point);
  tree_.bus()->call(std::move(m), [this, name = login.name](DBusMessage *answer) {
    if (joining_ != name) return;
    DBusMessageIter result;
    if (!answer) failed_ = std::exchange(joining_, {});
    else if (dbus_message_iter_init(answer, &result)) added_ = read_string(&result);
    changed_();
  });
}

std::vector<Vpn> Network::vpns() const {
  std::vector<Vpn> out;
  for (const auto &[path, saved] : saved_) {
    if (!is_vpn(saved.type)) continue;
    Vpn vpn{.name = saved.name, .uuid = saved.uuid, .path = path, .active = {}};
    for (const auto &[active, interfaces] : tree_.all()) {
      const Properties *used = tree_.find(active, kActive);
      if (!used || get<std::string>(*used, "Connection") != path) continue;
      const std::int64_t state = get<std::int64_t>(*used, "State");
      vpn.on = state == kActivated;
      vpn.connecting = state == kActivating;
      if (vpn.on || vpn.connecting) vpn.active = active;
    }
    out.push_back(std::move(vpn));
  }
  std::ranges::sort(out, {}, &Vpn::name);
  return out;
}

void Network::stop(const Vpn &vpn) {
  if (!tree_.bus() || vpn.active.empty()) return;
  Message m = method_call(kService, kPath, kService, "DeactivateConnection");
  if (!m) return;
  DBusMessageIter it;
  dbus_message_iter_init_append(m.get(), &it);
  add_path(&it, vpn.active);
  tree_.bus()->call(std::move(m), [this](DBusMessage *) { changed_(); });
}

void Network::forget(const Vpn &vpn) {
  if (tree_.bus()) tree_.bus()->send(method_call(kService, vpn.path, kConnection, "Delete"));
}

void Network::on_device_state(std::int64_t state) {
  if (joining_.empty()) return;
  if (state == kStateActivated) {
    joining_.clear();
    added_.clear();
  } else if (state == kStateFailed) {
    failed_ = std::exchange(joining_, {});
    // With a wrong password it would only fail again.
    if (!added_.empty())
      tree_.bus()->send(method_call(kService, std::exchange(added_, {}), kConnection, "Delete"));
  }
}

std::vector<NetworkCard> Network::cards() const {
  constexpr std::int64_t kEthernet = 1, kWifi = 2;  // NMDeviceType
  constexpr int kKilo = 1000;
  std::vector<NetworkCard> out;
  for (const auto &[path, interfaces] : tree_.all()) {
    const Properties *device = tree_.find(path, kDevice);
    if (!device) continue;
    const std::int64_t type = get<std::int64_t>(*device, "DeviceType");
    if (type != kEthernet && type != kWifi) continue;  // bridges, containers and so on
    NetworkCard card;
    card.path = path;
    card.interface = get<std::string>(*device, "Interface");
    card.hardware_address = get<std::string>(*device, "HwAddress");
    card.wifi = type == kWifi;
    card.connected = get<std::int64_t>(*device, "State") == kStateActivated;
    if (const Properties *active = tree_.find(get<std::string>(*device, "ActiveConnection"), kActive))
      card.connection = get<std::string>(*active, "Uuid");
    if (const Properties *cable = tree_.find(path, kCable)) {
      card.plugged = get<bool>(*cable, "Carrier", true);
      card.megabits = static_cast<int>(std::clamp<std::int64_t>(get<std::int64_t>(*cable, "Speed"), 0, 10'000'000));
    }
    if (const Properties *wireless = tree_.find(path, kWireless))
      card.megabits =
          static_cast<int>(std::clamp<std::int64_t>(get<std::int64_t>(*wireless, "Bitrate") / kKilo, 0, 10'000'000));
    if (card.connected)
      for (const auto &[which, interface] :
           {std::pair{"Ip4Config", "org.freedesktop.NetworkManager.IP4Config"},
            std::pair{"Ip6Config", "org.freedesktop.NetworkManager.IP6Config"}}) {
        const Properties *ip = tree_.find(get<std::string>(*device, which), interface);
        if (!ip) continue;
        const auto add = [ip](const char *name, std::vector<std::string> &to) {
          for (std::string &address : get<std::vector<std::string>>(*ip, name)) to.push_back(std::move(address));
        };
        add("AddressData", card.addresses);
        add("NameserverData", card.dns);
        if (card.gateway.empty()) card.gateway = get<std::string>(*ip, "Gateway");
      }
    out.push_back(std::move(card));
  }
  return out;
}

void Network::forget(const WifiNetwork &network) {
  if (tree_.bus() && !network.saved.empty())
    tree_.bus()->send(method_call(kService, network.saved, kConnection, "Delete"));
}

void Network::use(const NetworkCard &card, bool on) {
  if (!tree_.bus()) return;
  if (!on) return tree_.bus()->send(method_call(kService, card.path, kDevice, "Disconnect"));
  Message m = method_call(kService, kPath, kService, "ActivateConnection");
  if (!m) return;
  DBusMessageIter it;
  dbus_message_iter_init_append(m.get(), &it);
  add_path(&it, {});  // any connection that fits
  add_path(&it, card.path);
  add_path(&it, {});
  tree_.bus()->call(std::move(m), [this](DBusMessage *) { changed_(); });
}

void Network::leave() {
  if (tree_.bus() && !wifi_.empty())
    tree_.bus()->send(method_call(kService, wifi_, kDevice, "Disconnect"));
}

}  // namespace nde
