// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "usb_watch.hpp"

#include <utility>

#ifdef NDE_HAS_UDEV
#include <NTK/Ntk.H>

#include <string_view>

#include "i18n.hpp"
#include "text.hpp"
#include "udev.hpp"
#endif

namespace nde {

#ifdef NDE_HAS_UDEV

namespace {

constexpr const char *kSubsystem = "usb", *kType = "usb_device";
constexpr std::string_view kHub = "09";       // bDeviceClass in the USB specification
constexpr std::string_view kStorage = ":08";  // an interface's class, in udev's list of them

}  // namespace

struct UsbWatch::Link {
  Udev context{udev_new()};
  UdevMonitor monitor = udev_listen(context.get(), kSubsystem, kType);  // goes before the context
  int fd = -1;
};

UsbWatch::UsbWatch(std::function<void(const std::string &, bool)> changed)
    : changed_(std::move(changed)), link_(std::make_unique<Link>()) {
  if (!link_->monitor) return;
  find_all();
  link_->fd = udev_monitor_get_fd(link_->monitor.get());
  if (link_->fd >= 0) Ntk::add_fd(link_->fd, NTK_READ, on_readable, this);
}

UsbWatch::~UsbWatch() {
  if (link_->fd >= 0) Ntk::remove_fd(link_->fd);
}

void UsbWatch::find_all() {
  const UdevSearch search(udev_enumerate_new(link_->context.get()));
  if (!search || udev_enumerate_add_match_subsystem(search.get(), kSubsystem) < 0 ||
      udev_enumerate_add_match_property(search.get(), "DEVTYPE", kType) < 0 || udev_enumerate_scan_devices(search.get()) < 0)
    return;
  udev_list_entry *entry = nullptr;
  udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(search.get())) {
    const UdevDevice device(udev_device_new_from_syspath(link_->context.get(), udev_list_entry_get_name(entry)));
    if (device) add(device.get(), false);
  }
}

void UsbWatch::add(udev_device *device, bool tell) {
  if (udev_text(udev_device_get_sysattr_value(device, "bDeviceClass")) == kHub ||
      udev_text(udev_device_get_property_value(device, "ID_USB_INTERFACES")).find(kStorage) != std::string_view::npos)
    return;
  const std::string_view product = udev_text(udev_device_get_sysattr_value(device, "product"));
  // TRANSLATORS: a device that doesn't say what it is
  const std::string name = product.empty() ? std::string(_("USB device")) : printable(std::string(product));
  const auto [it, is_new] = names_.insert_or_assign(std::string(udev_text(udev_device_get_syspath(device))), name);
  if (tell && is_new) changed_(name, true);
}

void UsbWatch::on_readable(int, void *data) {
  auto *self = static_cast<UsbWatch *>(data);
  const UdevDevice device(udev_monitor_receive_device(self->link_->monitor.get()));
  if (!device) return;
  const std::string_view action = udev_text(udev_device_get_action(device.get()));
  if (action == "add") return self->add(device.get(), true);
  if (action != "remove") return;
  const auto it = self->names_.find(std::string(udev_text(udev_device_get_syspath(device.get()))));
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
