// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "input.hpp"

#include <NTK/Ntk.H>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/extensions/XInput2.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

#include "launch.hpp"
#include "settings_client.hpp"

namespace nde {

namespace {

constexpr std::array<const char *, 9> kSettings{
    kMouseSpeed, kMouseAcceleration, kMouseNaturalScrolling, kMouseLeftHanded, kTouchpadTapping,
    kTouchpadNaturalScrolling, kKeyboardLayout, kKeyRepeatDelay, kKeyRepeatRate};
constexpr const char *kTapping = "libinput Tapping Enabled";  // only touchpads have it

// A device that has just been unplugged is no reason to end.
class IgnoreErrors {
 public:
  explicit IgnoreErrors(::Display *display) : display_(display) {
    XSync(display_, False);
    before_ = XSetErrorHandler([](::Display *, XErrorEvent *) { return 0; });
  }
  ~IgnoreErrors() {
    XSync(display_, False);
    XSetErrorHandler(before_);
  }
  IgnoreErrors(const IgnoreErrors &) = delete;
  IgnoreErrors &operator=(const IgnoreErrors &) = delete;

 private:
  ::Display *display_;
  XErrorHandler before_;
};

struct Property {
  Atom name = None, type = None;
  int format = 0;
  unsigned long count = 0;
};

Property find_property(::Display *display, int device, const char *name) {
  Property p{.name = XInternAtom(display, name, True)};
  if (p.name == None) return {};
  unsigned long left = 0;
  unsigned char *data = nullptr;
  constexpr long kMost = 8;
  const Status status = XIGetProperty(display, device, p.name, 0, kMost, False, AnyPropertyType, &p.type, &p.format,
                                      &p.count, &left, &data);
  if (data) XFree(data);
  return status == Success && p.type != None && p.count > 0 ? p : Property();
}

}  // namespace

Input::Input(const Store &store) : store_(store), display_(XOpenDisplay(nullptr)) {
  if (!display_) return;
  int event = 0, error = 0, major = 2, minor = 0;
  if (!XQueryExtension(display_.get(), "XInputExtension", &opcode_, &event, &error) ||
      XIQueryVersion(display_.get(), &major, &minor) != Success)
    opcode_ = 0;
  if (opcode_) {
    std::array<unsigned char, XIMaskLen(XI_HierarchyChanged)> bits{};
    XISetMask(bits.data(), XI_HierarchyChanged);
    XIEventMask mask{XIAllDevices, static_cast<int>(bits.size()), bits.data()};
    XISelectEvents(display_.get(), DefaultRootWindow(display_.get()), &mask, 1);
  }
  XFlush(display_.get());
  Ntk::add_fd(ConnectionNumber(display_.get()), NTK_READ, on_event, this);
  apply();
}

Input::~Input() {
  Ntk::remove_timeout(on_apply, this);
  if (display_) Ntk::remove_fd(ConnectionNumber(display_.get()));
}

void Input::on_event(int, void *self) {
  auto *const input = static_cast<Input *>(self);
  bool others = false;
  while (XPending(input->display_.get())) {
    XEvent event;
    XNextEvent(input->display_.get(), &event);
    others = others || (event.type == GenericEvent && event.xcookie.extension == input->opcode_);
  }
  if (!others) return;
  // One device comes as several, one after the other.
  constexpr double kSoon = 0.3;
  Ntk::remove_timeout(on_apply, self);
  Ntk::add_timeout(kSoon, on_apply, self);
}

void Input::on_apply(void *self) { static_cast<Input *>(self)->apply(); }

bool Input::changed(const std::string &setting) {
  if (std::ranges::find(kSettings, setting) == kSettings.end()) return false;
  touched_.insert(setting);
  apply();
  return true;
}

bool Input::wanted(const char *setting) const { return touched_.contains(setting) || !store_.is_default(setting); }

void Input::apply() {
  if (!display_) return;
  apply_keyboard();
  if (!opcode_) return;
  int count = 0;
  XIDeviceInfo *const devices = XIQueryDevice(display_.get(), XIAllDevices, &count);
  if (!devices) return;
  {
    const IgnoreErrors ignore(display_.get());
    for (int i = 0; i < count; ++i)
      if (devices[i].use == XISlavePointer || devices[i].use == XIFloatingSlave) apply_pointer(devices[i].deviceid);
  }
  XIFreeDeviceInfo(devices);
}

void Input::set_flag(int device, const char *name, bool on) {
  const Property p = find_property(display_.get(), device, name);
  constexpr int kByte = 8;
  if (p.name == None || p.format != kByte || p.count != 1) return;
  unsigned char value = on;
  XIChangeProperty(display_.get(), device, p.name, p.type, kByte, XIPropModeReplace, &value, 1);
}

void Input::apply_pointer(int device) {
  const bool touchpad = find_property(display_.get(), device, kTapping).name != None;
  if (touchpad) {
    if (wanted(kTouchpadTapping)) set_flag(device, kTapping, store_.on(kTouchpadTapping));
    if (wanted(kTouchpadNaturalScrolling))
      set_flag(device, "libinput Natural Scrolling Enabled", store_.on(kTouchpadNaturalScrolling));
    return;
  }
  if (wanted(kMouseNaturalScrolling))
    set_flag(device, "libinput Natural Scrolling Enabled", store_.on(kMouseNaturalScrolling));
  if (wanted(kMouseLeftHanded)) set_flag(device, "libinput Left Handed Enabled", store_.on(kMouseLeftHanded));
  if (wanted(kMouseSpeed)) {
    const Property p = find_property(display_.get(), device, "libinput Accel Speed");
    constexpr int kFloat = 32;
    if (p.name != None && p.format == kFloat && p.count == 1) {
      constexpr float kMiddle = 100;
      const float speed = (static_cast<float>(store_.number(kMouseSpeed)) - kMiddle) / kMiddle;  // -1 to 1
      std::uint32_t bits = 0;
      static_assert(sizeof bits == sizeof speed);
      std::memcpy(&bits, &speed, sizeof bits);
      XIChangeProperty(display_.get(), device, p.name, p.type, kFloat, XIPropModeReplace,
                       reinterpret_cast<unsigned char *>(&bits), 1);
    }
  }
  if (wanted(kMouseAcceleration)) {
    // One of adaptive, flat and, in newer versions, custom.
    const Property p = find_property(display_.get(), device, "libinput Accel Profile Enabled");
    std::array<unsigned char, 3> profiles{};
    constexpr int kByte = 8;
    if (p.name != None && p.format == kByte && p.count >= 2 && p.count <= profiles.size()) {
      profiles[store_.on(kMouseAcceleration) ? 0 : 1] = 1;
      XIChangeProperty(display_.get(), device, p.name, p.type, kByte, XIPropModeReplace, profiles.data(),
                       static_cast<int>(p.count));
    }
  }
}

void Input::apply_keyboard() {
  // The store lets only the letters of names through, and "-" can't come first.
  if (const std::string layout = store_.text(kKeyboardLayout); !layout.empty() && layout[0] != '-') {
    if (const int error = launch({"setxkbmap", "-layout", layout}, {}))
      std::fprintf(stderr, "nexo-settingsd: cannot run setxkbmap: %s\n", std::strerror(error));
  }
  if (!wanted(kKeyRepeatDelay) && !wanted(kKeyRepeatRate)) return;
  constexpr unsigned kSecond = 1000;
  XkbSetAutoRepeatRate(display_.get(), XkbUseCoreKbd, store_.number(kKeyRepeatDelay),
                       kSecond / std::max(store_.number(kKeyRepeatRate), 1U));
  XFlush(display_.get());
}

}  // namespace nde
