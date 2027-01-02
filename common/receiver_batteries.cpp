// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "receiver_batteries.hpp"

#include <utility>

#ifdef NDE_HAS_UDEV
#include <NTK/Ntk.H>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <string_view>

#include "hidpp.hpp"
#include "udev.hpp"
#endif

namespace nde {

#ifdef NDE_HAS_UDEV

namespace {

constexpr double kPatience = 1;        // seconds for an answer; one that sleeps gives none
constexpr double kSoon = 15;           // while nothing is known: it may wake up
constexpr double kSeldom = 10 * 60.0;  // batteries of these last for months

// The interface of the receiver that speaks HID++. Its others are the keys themselves: not our business.
bool speaks_hidpp(udev_device *device) {
  udev_device *const usb = udev_device_get_parent_with_subsystem_devtype(device, "usb", "usb_interface");
  constexpr std::string_view kBolt = "usb:v046DpC548", kInterface = "in02";
  const std::string_view name = usb ? udev_text(udev_device_get_sysattr_value(usb, "modalias")) : "";
  return name.starts_with(kBolt) && name.ends_with(kInterface);
}

}  // namespace

struct ReceiverBatteries::Link {
  Link(ReceiverBatteries *all, std::string path, int device)
      : owner(all), node(std::move(path)), fd(device), receiver(node, [this](std::span<const std::uint8_t> message) { send(message); }) {
    Ntk::add_fd(fd, NTK_READ, on_readable, this);
  }
  ~Link() {
    Ntk::remove_timeout(on_silence, this);
    Ntk::remove_fd(fd);
    close(fd);
  }
  Link(const Link &) = delete;
  Link &operator=(const Link &) = delete;

  void send(std::span<const std::uint8_t> message) {
    Ntk::remove_timeout(on_silence, this);
    ssize_t written = 0;
    do written = write(fd, message.data(), message.size());
    while (written < 0 && errno == EINTR);
    if (written < 0 && errno != EAGAIN) gone = errno == ENODEV || errno == EIO;
    Ntk::add_timeout(kPatience, on_silence, this);  // also when it wasn't sent: the next one is asked
  }

  ReceiverBatteries *const owner;
  const std::string node;
  const int fd;
  bool gone = false;  // pulled out
  HidppReceiver receiver;
};

ReceiverBatteries::ReceiverBatteries(std::function<void()> changed) : changed_(std::move(changed)) {
  if (!std::getenv("NDE_NO_KERNEL_BATTERIES")) look();  // for the tests, as the kernel's
}

ReceiverBatteries::~ReceiverBatteries() { Ntk::remove_timeout(on_look, this); }

void ReceiverBatteries::look() {
  const Udev context(udev_new());
  const UdevSearch search(context ? udev_enumerate_new(context.get()) : nullptr);
  std::vector<std::string> nodes;
  if (search && udev_enumerate_add_match_subsystem(search.get(), "hidraw") >= 0 && udev_enumerate_scan_devices(search.get()) >= 0) {
    udev_list_entry *entry = nullptr;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
      const UdevDevice device(udev_device_new_from_syspath(context.get(), udev_list_entry_get_name(entry)));
      if (device && speaks_hidpp(device.get())) nodes.emplace_back(udev_text(udev_device_get_devnode(device.get())));
    }
  }
  std::erase_if(links_, [&nodes](const auto &link) { return link->gone || std::ranges::find(nodes, link->node) == nodes.end(); });
  for (const std::string &node : nodes) {
    if (node.empty() || std::ranges::any_of(links_, [&node](const auto &link) { return link->node == node; })) continue;
    if (const int fd = open(node.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC); fd >= 0)
      links_.push_back(std::make_unique<Link>(this, node, fd));
  }
  tell();
  for (const auto &link : links_) link->receiver.ask();
  const bool all_known = !links_.empty() && std::ranges::all_of(links_, [](const auto &link) { return link->receiver.knows_any(); });
  Ntk::add_timeout(all_known ? kSeldom : kSoon, on_look, this);
}

std::vector<Battery> ReceiverBatteries::all() const {
  std::vector<Battery> out;
  for (const auto &link : links_)
    for (Battery &battery : link->receiver.batteries()) out.push_back(std::move(battery));
  return out;
}

void ReceiverBatteries::tell() {
  std::vector<Battery> now = all();
  if (now == told_) return;
  told_ = std::move(now);
  changed_();
}

void ReceiverBatteries::on_look(void *self) { static_cast<ReceiverBatteries *>(self)->look(); }

void ReceiverBatteries::on_silence(void *data) { static_cast<Link *>(data)->receiver.no_answer(); }

void ReceiverBatteries::on_readable(int fd, void *data) {
  auto *link = static_cast<Link *>(data);
  constexpr std::size_t kLargest = 64;
  std::array<std::uint8_t, kLargest> message{};
  const ssize_t length = read(fd, message.data(), message.size());  // hidraw gives one message at a time
  if (length < 0 && (errno == EINTR || errno == EAGAIN)) return;
  if (length <= 0) {
    link->gone = true;
    Ntk::remove_fd(fd);  // it would be readable for ever; look() ends the rest
    return;
  }
  link->receiver.read(std::span(message).first(static_cast<std::size_t>(length)));
  if (!link->receiver.waiting()) Ntk::remove_timeout(on_silence, link);
  link->owner->tell();
}

#else

struct ReceiverBatteries::Link {};
ReceiverBatteries::ReceiverBatteries(std::function<void()> changed) : changed_(std::move(changed)) {}
ReceiverBatteries::~ReceiverBatteries() = default;
std::vector<Battery> ReceiverBatteries::all() const { return {}; }

#endif

}  // namespace nde
