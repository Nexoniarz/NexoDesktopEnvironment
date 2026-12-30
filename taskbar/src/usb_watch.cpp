// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "usb_watch.hpp"

#include <utility>

#ifdef NDE_HAS_UDEV
#include <NTK/Ntk.H>
#include <libudev.h>

#include <string_view>

#include "i18n.hpp"
#include "text.hpp"
#endif

namespace nde {

#ifdef NDE_HAS_UDEV

namespace {

constexpr const char *kSubsystem = "usb", *kType = "usb_device";
constexpr std::string_view kHub = "09";       // bDeviceClass in the USB specification
constexpr std::string_view kStorage = ":08";  // an interface's class, in udev's list of them

template <auto Free>
struct Deleter {
  template <typename T>
  void operator()(T *p) const noexcept { Free(p); }
};
using Device = std::unique_ptr<udev_device, Deleter<udev_device_unref>>;
using Search = std::unique_ptr<udev_enumerate, Deleter<udev_enumerate_unref>>;

std::string_view text_of(const char *text) { return text ? text : ""; }

}  // namespace

struct UsbWatch::Link {
  std::unique_ptr<udev, Deleter<udev_unref>> context;
  std::unique_ptr<udev_monitor, Deleter<udev_monitor_unref>> monitor;  // before the context
  int fd = -1;
};

UsbWatch::UsbWatch(std::function<void(const std::string &, bool)> changed)
    : changed_(std::move(changed)), link_(std::make_unique<Link>()) {
  link_->context.reset(udev_new());
  if (!link_->context) return;
  link_->monitor.reset(udev_monitor_new_from_netlink(link_->context.get(), "udev"));
  udev_monitor *const monitor = link_->monitor.get();
  if (!monitor || udev_monitor_filter_add_match_subsystem_devtype(monitor, kSubsystem, kType) < 0 ||
      udev_monitor_enable_receiving(monitor) < 0)
    return;
  find_all();
  link_->fd = udev_monitor_get_fd(monitor);
  if (link_->fd >= 0) Ntk::add_fd(link_->fd, NTK_READ, on_readable, this);
}

UsbWatch::~UsbWatch() {
  if (link_->fd >= 0) Ntk::remove_fd(link_->fd);
}

void UsbWatch::find_all() {
  const Search search(udev_enumerate_new(link_->context.get()));
  if (!search || udev_enumerate_add_match_subsystem(search.get(), kSubsystem) < 0 ||
      udev_enumerate_add_match_property(search.get(), "DEVTYPE", kType) < 0 || udev_enumerate_scan_devices(search.get()) < 0)
    return;
  udev_list_entry *entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
    const Device device(udev_device_new_from_syspath(link_->context.get(), udev_list_entry_get_name(entry)));
    if (device) add(device.get(), false);
  }
}

void UsbWatch::add(udev_device *device, bool tell) {
  if (text_of(udev_device_get_sysattr_value(device, "bDeviceClass")) == kHub ||
      text_of(udev_device_get_property_value(device, "ID_USB_INTERFACES")).find(kStorage) != std::string_view::npos)
    return;
  const std::string_view product = text_of(udev_device_get_sysattr_value(device, "product"));
  // TRANSLATORS: a device that doesn't say what it is
  const std::string name = product.empty() ? std::string(_("USB device")) : printable(std::string(product));
  const auto [it, is_new] = names_.insert_or_assign(std::string(text_of(udev_device_get_syspath(device))), name);
  if (tell && is_new) changed_(name, true);
}

void UsbWatch::on_readable(int, void *data) {
  auto *self = static_cast<UsbWatch *>(data);
  const Device device(udev_monitor_receive_device(self->link_->monitor.get()));
  if (!device) return;
  const std::string_view action = text_of(udev_device_get_action(device.get()));
  if (action == "add") return self->add(device.get(), true);
  if (action != "remove") return;
  const auto it = self->names_.find(std::string(text_of(udev_device_get_syspath(device.get()))));
  if (it == self->names_.end()) return;
  const std::string name = it->second;
  self->names_.erase(it);
  self->changed_(name, false);
}

#else

struct UsbWatch::Link {};
UsbWatch::UsbWatch(std::function<void(const std::string &, bool)> changed) : changed_(std::move(changed)) {}
UsbWatch::~UsbWatch() = default;

#endif

}  // namespace nde
