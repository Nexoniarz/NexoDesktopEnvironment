// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "pad_devices.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifdef NDE_HAS_EVDEV
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <climits>

#include "udev.hpp"
#endif

namespace nde {

struct PadDevices::Device {
  PadInfo info;
  std::string node;
  int fd = -1;  // none: of a script
  PadReader reader;
};

struct PadDevices::Link {
#ifdef NDE_HAS_EVDEV
  Udev context{udev_new()};
  UdevMonitor monitor = udev_listen(context.get(), "input", nullptr);  // goes before the context
#endif
  int fd = -1;
  // For the tests, which must not make devices that the whole computer sees: a file to
  // which they add what controllers do.
  std::ifstream script;
};

PadDevices::PadDevices(Handlers handlers) : handlers_(std::move(handlers)), link_(std::make_unique<Link>()) {
  if (const char *script = std::getenv("NDE_PADS_SCRIPT")) {
    link_->script.open(script);
    Ntk::add_timeout(0, on_script, this);
    return;
  }
#ifdef NDE_HAS_EVDEV
  if (!link_->monitor) return;
  link_->fd = udev_monitor_get_fd(link_->monitor.get());
  if (link_->fd >= 0) Ntk::add_fd(link_->fd, NTK_READ, on_change, this);
  look();
#endif
}

PadDevices::~PadDevices() {
  Ntk::remove_timeout(on_script, this);
  if (link_->fd >= 0) Ntk::remove_fd(link_->fd);
  while (!devices_.empty()) {
    const int fd = devices_.back()->fd;
    if (fd >= 0) drop(fd);
    else devices_.pop_back();
  }
}

std::vector<PadInfo> PadDevices::all() const {
  std::vector<PadInfo> out;
  for (const auto &device : devices_) out.push_back(device->info);
  return out;
}

void PadDevices::tell(const PadInfo &info, const std::vector<PadEvent> &events) {
  for (const PadEvent &event : events) handlers_.heard(info, event);
}

// "pad ID KIND NAME", "gone ID", "press ID KEY", "release ID KEY", "move ID AXIS PART"
void PadDevices::hear_line(const std::string &line) {
  std::istringstream words(line);
  std::string what, id, rest;
  words >> what >> id >> rest;
  const auto device = std::ranges::find_if(devices_, [&id](const auto &d) { return d->info.id == id; });
  if (what == "pad" && device == devices_.end()) {
    const auto kind = std::ranges::find(kPadKinds, rest, &std::pair<PadKind, std::string_view>::second);
    std::string name;
    std::getline(words >> std::ws, name);
    devices_.push_back(std::make_unique<Device>(Device{
        .info = {.id = id, .name = name, .kind = kind == kPadKinds.end() ? PadKind::Other : kind->first}, .node = {}, .reader = {{}, false}}));
    return handlers_.changed();  // the iterator is for the list as it was
  }
  if (device == devices_.end()) return;
  const PadInfo info = (*device)->info;  // whoever hears may change the list
  if (what == "gone") {
    devices_.erase(device);
    handlers_.changed();
  } else if (what == "move") {
    double part = 0;
    words >> part;
    for (const auto &[axis, name] : {std::pair{PadAxis::LeftX, "lx"}, {PadAxis::LeftY, "ly"}, {PadAxis::RightX, "rx"}, {PadAxis::RightY, "ry"}})
      if (rest == name) handlers_.heard(info, PadMove{axis, part});
  } else if (const auto key = pad_key_by_name(rest)) {
    handlers_.heard(info, PadPress{*key, what == "press"});
  }
}

void PadDevices::on_script(void *data) {
  constexpr double kOften = 0.01;
  auto *self = static_cast<PadDevices *>(data);
  Ntk::repeat_timeout(kOften, on_script, data);
  for (std::string line; std::getline(self->link_->script, line);) self->hear_line(line);
  self->link_->script.clear();  // there may be more
}

#ifdef NDE_HAS_EVDEV

namespace {

// Steam makes a controller of its own out of each, which would do everything twice.
constexpr unsigned kValve = 0x28de, kSteamVirtual = 0x11ff;

std::string_view property(udev_device *device, const char *name) { return udev_text(udev_device_get_property_value(device, name)); }

unsigned hex(const char *text) {
  const std::string_view digits = udev_text(text);
  constexpr int kHex = 16;
  unsigned out = 0;
  std::from_chars(digits.data(), digits.data() + digits.size(), out, kHex);
  return out;
}

template <std::size_t Bits>
using BitArray = std::array<unsigned long, Bits / (sizeof(unsigned long) * CHAR_BIT) + 1>;

template <typename Words>
std::vector<std::uint16_t> numbers_of(const Words &words) {
  constexpr std::size_t kWord = sizeof(unsigned long) * CHAR_BIT;
  std::vector<std::uint16_t> out;
  for (std::size_t i = 0; i < words.size() * kWord; ++i)
    if ((words[i / kWord] >> (i % kWord) & 1UL) != 0) out.push_back(static_cast<std::uint16_t>(i));
  return out;
}

}  // namespace

void PadDevices::look() {
  udev *const context = link_->context.get();
  const UdevSearch search(udev_enumerate_new(context));
  if (!search || udev_enumerate_add_match_subsystem(search.get(), "input") < 0 ||
      udev_enumerate_add_match_property(search.get(), "ID_INPUT_JOYSTICK", "1") < 0 || udev_enumerate_scan_devices(search.get()) < 0)
    return;
  const std::size_t before = devices_.size();
  udev_list_entry *entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
    const UdevDevice device(udev_device_new_from_syspath(context, udev_list_entry_get_name(entry)));
    if (!device) continue;
    const std::string node(udev_text(udev_device_get_devnode(device.get())));
    if (!node.starts_with("/dev/input/event") || property(device.get(), "ID_INPUT_ACCELEROMETER") == "1" ||
        std::ranges::any_of(devices_, [&node](const auto &d) { return d->node == node; }))
      continue;
    udev_device *const input = udev_device_get_parent(device.get());  // it belongs to the device
    if (!input) continue;
    const auto about = [input](const char *name) { return udev_device_get_sysattr_value(input, name); };
    const unsigned vendor = hex(about("id/vendor")), product = hex(about("id/product"));
    if (vendor == kValve && product == kSteamVirtual) continue;
    const std::string name(udev_text(about("name"))), serial(udev_text(about("uniq")));
    std::string id = serial;
    std::erase_if(id, [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '='; });
    if (id.empty()) id = std::string(udev_text(about("id/vendor"))) + ":" + std::string(udev_text(about("id/product")));
    // Two of the same model that have no number of their own.
    const auto there = [this](const std::string &one) { return std::ranges::any_of(devices_, [&one](const auto &d) { return d->info.id == one; }); };
    if (there(id))
      for (int i = 2;; ++i)
        if (const std::string next = id + "#" + std::to_string(i); !there(next)) {
          id = next;
          break;
        }
    udev_device *const maker = udev_device_get_parent(input);
    const bool xpad = vendor == 0x045e || (maker && udev_text(udev_device_get_driver(maker)) == "xpad");
    open_device(node, {.id = std::move(id), .name = name, .kind = xpad ? PadKind::Xbox : pad_kind(vendor, name)}, xpad);
  }
  if (devices_.size() != before) handlers_.changed();
}

void PadDevices::open_device(const std::string &node, const PadInfo &info, bool xbox_codes) {
  const int fd = open(node.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return;  // udev may not have given it to us yet, and tells when it has
  BitArray<KEY_MAX> keys{};
  BitArray<ABS_MAX> axes{};
  if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys.data()) < 0 || ioctl(fd, EVIOCGBIT(EV_ABS, sizeof axes), axes.data()) < 0 ||
      !PadReader::is_pad(numbers_of(keys))) {
    close(fd);
    return;
  }
  std::map<std::uint16_t, PadReader::Range> ranges;
  for (const std::uint16_t code : numbers_of(axes)) {
    input_absinfo about{};
    if (ioctl(fd, EVIOCGABS(code), &about) >= 0) ranges[code] = {about.minimum, about.maximum};
  }
  devices_.push_back(std::make_unique<Device>(Device{.info = info, .node = node, .fd = fd, .reader = PadReader(std::move(ranges), xbox_codes)}));
  Ntk::add_fd(fd, NTK_READ, on_readable, this);
}

void PadDevices::drop(int fd) {
  Ntk::remove_fd(fd);
  close(fd);
  std::erase_if(devices_, [fd](const auto &d) { return d->fd == fd; });
}

void PadDevices::read(int fd) {
  constexpr std::size_t kMany = 64;
  std::array<input_event, kMany> events{};
  const ssize_t got = ::read(fd, events.data(), sizeof events);
  if (got < 0 && (errno == EAGAIN || errno == EINTR)) return;
  if (got <= 0) {  // it was pulled out, or is switched off
    drop(fd);
    handlers_.changed();
    return;
  }
  for (std::size_t i = 0; i < static_cast<std::size_t>(got) / sizeof(input_event); ++i) {
    // Each time, as whoever hears it may do anything.
    const auto device = std::ranges::find_if(devices_, [fd](const auto &d) { return d->fd == fd; });
    if (device == devices_.end()) return;
    const input_event &e = events[i];
    const PadInfo info = (*device)->info;
    constexpr int kRepeated = 2;
    if (e.type == EV_KEY && e.value != kRepeated) tell(info, (*device)->reader.key(e.code, e.value != 0));
    if (e.type == EV_ABS) tell(info, (*device)->reader.axis(e.code, e.value));
  }
}

void PadDevices::on_readable(int fd, void *self) { static_cast<PadDevices *>(self)->read(fd); }

void PadDevices::on_change(int, void *data) {
  auto *self = static_cast<PadDevices *>(data);
  if (const UdevDevice device(udev_monitor_receive_device(self->link_->monitor.get())); device) self->look();
}

void PadDevices::grab(const std::string &id, bool on) {
  for (const auto &device : devices_)
    if (device->info.id == id && device->fd >= 0) ioctl(device->fd, EVIOCGRAB, on ? 1 : 0);  // another may have it: then it stays as it is
}

#else

void PadDevices::look() {}
void PadDevices::open_device(const std::string &, const PadInfo &, bool) {}
void PadDevices::drop(int) {}
void PadDevices::read(int) {}
void PadDevices::on_readable(int, void *) {}
void PadDevices::on_change(int, void *) {}
void PadDevices::grab(const std::string &, bool) {}

#endif

}  // namespace nde
