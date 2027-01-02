// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "headphone_battery.hpp"

#include <NTK/Ntk.H>

#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <utility>
#include <vector>

#include "edifier.hpp"

namespace nde {

namespace {

constexpr const char *kBlueZ = "org.bluez", *kBlueZPath = "/org/bluez";
constexpr const char *kDevice = "org.bluez.Device1", *kBattery = "org.bluez.Battery1";
constexpr const char *kProfiles = "org.bluez.ProfileManager1", *kProfile = "org.bluez.Profile1";
constexpr const char *kProviders = "org.bluez.BatteryProviderManager1", *kProvided = "org.bluez.BatteryProvider1";
constexpr const char *kObjects = "org.freedesktop.DBus.ObjectManager", *kProperties = "org.freedesktop.DBus.Properties";
constexpr const char *kProfilePath = "/org/nexodesktop/HeadphoneBattery";
constexpr const char *kBatteriesPath = "/org/nexodesktop/HeadphoneBatteries";

constexpr double kFirst = 3;         // seconds: the music goes first
constexpr double kEach = 5 * 60.0;   // a connection each time, so not often
constexpr double kPatience = 5;      // for the answer
constexpr std::size_t kLongestAnswer = 4096;
constexpr int kConnectMs = 20000;

std::string adapter_of(const std::string &device) { return device.substr(0, device.rfind('/')); }

std::string battery_path(const std::string &device) {
  return kBatteriesPath + device.substr(device.rfind('/'));  // ".../dev_00_11_22_33_44_55"
}

// A dictionary from strings to variants, while it is written.
class Dict {
 public:
  explicit Dict(DBusMessageIter *in) : in_(in) { dbus_message_iter_open_container(in_, DBUS_TYPE_ARRAY, "{sv}", &dict_); }
  ~Dict() { dbus_message_iter_close_container(in_, &dict_); }
  Dict(const Dict &) = delete;
  Dict &operator=(const Dict &) = delete;

  void add(const char *name, int type, const void *value) {
    const std::array<char, 2> signature{static_cast<char>(type), 0};
    DBusMessageIter entry, variant;
    dbus_message_iter_open_container(&dict_, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, signature.data(), &variant);
    dbus_message_iter_append_basic(&variant, type, value);
    dbus_message_iter_close_container(&entry, &variant);
    dbus_message_iter_close_container(&dict_, &entry);
  }

 private:
  DBusMessageIter *in_, dict_{};
};

void append_battery(DBusMessageIter *out, const std::string &device, int percent) {
  Dict dict(out);
  const auto level = static_cast<unsigned char>(percent);
  const char *path = device.c_str(), *source = "Edifier";
  dict.add("Percentage", DBUS_TYPE_BYTE, &level);
  dict.add("Device", DBUS_TYPE_OBJECT_PATH, &path);
  dict.add("Source", DBUS_TYPE_STRING, &source);
}

// Its interfaces, of which there is one: a{sa{sv}}
void append_interfaces(DBusMessageIter *out, const std::string &device, int percent) {
  DBusMessageIter interfaces, entry;
  dbus_message_iter_open_container(out, DBUS_TYPE_ARRAY, "{sa{sv}}", &interfaces);
  dbus_message_iter_open_container(&interfaces, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
  dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &kProvided);
  append_battery(&entry, device, percent);
  dbus_message_iter_close_container(&interfaces, &entry);
  dbus_message_iter_close_container(out, &interfaces);
}

Message signal_from(const std::string &path, const char *interface, const char *name) {
  return Message(dbus_message_new_signal(path.c_str(), interface, name));
}

}  // namespace

HeadphoneBattery::HeadphoneBattery()
    : bus_(DBUS_BUS_SYSTEM, [this](DBusMessage *message) { return handle(message); }),
      tree_(kBlueZ, "/", {.changed = [this] { devices_changed(); }, .now = {}}) {}

HeadphoneBattery::~HeadphoneBattery() {
  hang_up();
  Ntk::remove_timeout(on_ask, this);
}

void HeadphoneBattery::devices_changed() {
  if (!tree_.available()) {  // BlueZ is gone, and has forgotten us
    registered_ = false;
    adapter_.clear();
    headphones_.clear();
    return hang_up();
  }
  std::map<std::string, std::optional<int>> now;
  bool is_new = false;
  for (const auto &[path, interfaces] : tree_.all()) {
    const auto device = interfaces.find(kDevice);
    if (device == interfaces.end() || !get<bool>(device->second, "Connected")) continue;
    const auto services = get<std::vector<std::string>>(device->second, "UUIDs");
    if (std::ranges::find(services, kEdifierService) == services.end()) continue;
    const auto before = headphones_.find(path);
    const std::optional<int> percent = before == headphones_.end() ? std::nullopt : before->second;
    // They tell in the usual way as well, which costs nothing.
    if (!percent && interfaces.contains(kBattery)) continue;
    is_new = is_new || before == headphones_.end();
    now[path] = percent;
  }
  const auto before = std::exchange(headphones_, std::move(now));
  for (const auto &[device, percent] : before)
    if (percent && !headphones_.contains(device)) take_back(device);
  if (!asked_.empty() && !headphones_.contains(asked_)) hang_up();
  if (headphones_.empty()) return Ntk::remove_timeout(on_ask, this);
  if (is_new) {
    Ntk::remove_timeout(on_ask, this);
    Ntk::add_timeout(kFirst, on_ask, this);
  }
}

void HeadphoneBattery::on_ask(void *data) {
  auto *self = static_cast<HeadphoneBattery *>(data);
  self->ask_all();
  Ntk::add_timeout(kEach, on_ask, data);
}

void HeadphoneBattery::ask_all() {
  if (!registered_) {
    Message call = method_call(kBlueZ, kBlueZPath, kProfiles, "RegisterProfile");
    if (!call) return;
    DBusMessageIter it;
    dbus_message_iter_init_append(call.get(), &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &kProfilePath);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &kEdifierService);
    {
      Dict options(&it);
      const char *role = "client", *name = "Battery of headphones";
      const dbus_bool_t no = FALSE;
      options.add("Role", DBUS_TYPE_STRING, &role);
      options.add("Name", DBUS_TYPE_STRING, &name);
      options.add("AutoConnect", DBUS_TYPE_BOOLEAN, &no);
    }
    bus_.send(std::move(call));  // the bus keeps the order: it is there before we connect
    registered_ = true;
  }
  // One pair at a time; nobody wears two.
  if (!asked_.empty() || headphones_.empty()) return;
  asked_ = headphones_.begin()->first;
  Message call = method_call(kBlueZ, asked_, kDevice, "ConnectProfile");
  if (call) dbus_message_append_args(call.get(), DBUS_TYPE_STRING, &kEdifierService, DBUS_TYPE_INVALID);
  bus_.call(std::move(call), [this](DBusMessage *answer) {
    if (!answer && fd_ < 0) asked_.clear();  // the next time, then
  }, kConnectMs);
}

bool HeadphoneBattery::handle(DBusMessage *message) {
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL) return false;
  if (dbus_message_is_method_call(message, kObjects, "GetManagedObjects")) {
    bus_.send(list_of_batteries(message));
    return true;
  }
  if (!dbus_message_has_interface(message, kProfile)) return false;
  if (dbus_message_is_method_call(message, kProfile, "NewConnection")) connected(message);
  else if (dbus_message_is_method_call(message, kProfile, "RequestDisconnection")) hang_up();
  bus_.send(Message(dbus_message_new_method_return(message)));
  return true;
}

void HeadphoneBattery::connected(DBusMessage *message) {
  const char *device = nullptr;
  int fd = -1;
  // Only the first two: the rest is of no use for us.
  if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_OBJECT_PATH, &device, DBUS_TYPE_UNIX_FD, &fd, DBUS_TYPE_INVALID)) return;
  if (fd_ >= 0 || asked_ != device) {
    shutdown(fd, SHUT_RDWR);
    close(fd);
    return;
  }
  fd_ = fd;
  received_.clear();
  Ntk::add_timeout(kPatience, on_silence, this);
  const int flags = fcntl(fd_, F_GETFL);
  if (flags < 0 || fcntl(fd_, F_SETFL, flags | O_NONBLOCK) < 0) return hang_up();
  Ntk::add_fd(fd_, NTK_READ, on_readable, this);
  // A few bytes into a connection that is new: they fit, or it is broken.
  if (send(fd_, kAskEdifierBattery.data(), kAskEdifierBattery.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(kAskEdifierBattery.size())) hang_up();
}

void HeadphoneBattery::hang_up() {
  Ntk::remove_timeout(on_silence, this);
  asked_.clear();
  if (fd_ < 0) return;
  Ntk::remove_fd(fd_);
  // BlueZ has the same connection open, so closing ours would not end it.
  shutdown(fd_, SHUT_RDWR);
  close(std::exchange(fd_, -1));
}

void HeadphoneBattery::on_silence(void *self) { static_cast<HeadphoneBattery *>(self)->hang_up(); }
void HeadphoneBattery::on_readable(int, void *self) { static_cast<HeadphoneBattery *>(self)->read(); }

void HeadphoneBattery::read() {
  std::array<char, 256> bytes{};
  const ssize_t length = recv(fd_, bytes.data(), bytes.size(), 0);
  if (length < 0 && (errno == EINTR || errno == EAGAIN)) return;
  if (length <= 0) return hang_up();
  received_.append(bytes.data(), static_cast<std::size_t>(length));
  if (const std::optional<int> percent = edifier_battery(received_)) {
    const std::string device = asked_;
    hang_up();
    give(device, *percent);
  } else if (received_.size() > kLongestAnswer) {
    hang_up();
  }
}

void HeadphoneBattery::give(const std::string &device, int percent) {
  const auto it = headphones_.find(device);
  if (it == headphones_.end() || it->second == percent) return;
  const bool is_new = !it->second;
  it->second = percent;
  const std::string path = battery_path(device);
  const char *text = path.c_str();
  if (adapter_ != adapter_of(device)) {
    adapter_ = adapter_of(device);
    Message call = method_call(kBlueZ, adapter_, kProviders, "RegisterBatteryProvider");
    if (call) dbus_message_append_args(call.get(), DBUS_TYPE_OBJECT_PATH, &kBatteriesPath, DBUS_TYPE_INVALID);
    return bus_.send(std::move(call));  // it asks for the list then
  }
  DBusMessageIter it_out;
  if (is_new) {
    Message signal = signal_from(kBatteriesPath, kObjects, "InterfacesAdded");
    if (!signal) return;
    dbus_message_iter_init_append(signal.get(), &it_out);
    dbus_message_iter_append_basic(&it_out, DBUS_TYPE_OBJECT_PATH, &text);
    append_interfaces(&it_out, device, percent);
    return bus_.send(std::move(signal));
  }
  Message signal = signal_from(path, kProperties, "PropertiesChanged");
  if (!signal) return;
  dbus_message_iter_init_append(signal.get(), &it_out);
  dbus_message_iter_append_basic(&it_out, DBUS_TYPE_STRING, &kProvided);
  append_battery(&it_out, device, percent);
  DBusMessageIter none;
  dbus_message_iter_open_container(&it_out, DBUS_TYPE_ARRAY, "s", &none);
  dbus_message_iter_close_container(&it_out, &none);
  bus_.send(std::move(signal));
}

void HeadphoneBattery::take_back(const std::string &device) {
  const std::string path = battery_path(device);
  const char *text = path.c_str();
  Message signal = signal_from(kBatteriesPath, kObjects, "InterfacesRemoved");
  if (!signal) return;
  DBusMessageIter it, names;
  dbus_message_iter_init_append(signal.get(), &it);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &text);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &names);
  dbus_message_iter_append_basic(&names, DBUS_TYPE_STRING, &kProvided);
  dbus_message_iter_close_container(&it, &names);
  bus_.send(std::move(signal));
}

Message HeadphoneBattery::list_of_batteries(DBusMessage *question) const {
  Message answer(dbus_message_new_method_return(question));
  if (!answer) return answer;
  DBusMessageIter it, objects, entry;
  dbus_message_iter_init_append(answer.get(), &it);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{oa{sa{sv}}}", &objects);
  for (const auto &[device, percent] : headphones_) {
    if (!percent) continue;
    const std::string path = battery_path(device);
    const char *text = path.c_str();
    dbus_message_iter_open_container(&objects, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_OBJECT_PATH, &text);
    append_interfaces(&entry, device, *percent);
    dbus_message_iter_close_container(&objects, &entry);
  }
  dbus_message_iter_close_container(&it, &objects);
  return answer;
}

}  // namespace nde
