// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "night_light.hpp"

#include <NTK/Ntk.H>

#include "warmth.hpp"

namespace nde {

NightLight::NightLight() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *randr = xcb_get_extension_data(x_.conn(), &xcb_randr_id);
  if (!randr || !randr->present) return;
  const Reply<xcb_randr_query_version_reply_t> version(xcb_randr_query_version_reply(
      x_.conn(), xcb_randr_query_version(x_.conn(), 1, 3), nullptr));
  if (!version || (version->major_version == 1 && version->minor_version < 3)) return;
  usable_ = true;
  first_event_ = randr->first_event;
  // A monitor that comes, or gets another resolution, has its own light again.
  xcb_randr_select_input(x_.conn(), x_.root(),
                         XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE | XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE);
  xcb_flush(x_.conn());
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_event, this);
}

NightLight::~NightLight() {
  if (!usable_) return;
  Ntk::remove_fd(xcb_get_file_descriptor(x_.conn()));
  set(false, kelvin_);
  // An answer means that the server has read it all: what is still on its way
  // is lost when a connection closes with events nobody has read.
  const Reply<xcb_get_input_focus_reply_t> synced(
      xcb_get_input_focus_reply(x_.conn(), xcb_get_input_focus(x_.conn()), nullptr));
}

void NightLight::set(bool on, std::uint32_t kelvin) {
  if (!usable_) return;
  const bool was = on_;
  on_ = on;
  if (on) {
    // The light may still be warm from one of us that crashed: not ours to keep.
    kelvin_ = kelvin;
    apply();
  } else if (was) {
    for (const auto &[crtc, ramps] : before_) write(crtc, ramps);
    before_.clear();
  }
  xcb_flush(x_.conn());
}

std::vector<xcb_randr_crtc_t> NightLight::lit() const {
  const Reply<xcb_randr_get_screen_resources_current_reply_t> resources(
      xcb_randr_get_screen_resources_current_reply(
          x_.conn(), xcb_randr_get_screen_resources_current(x_.conn(), x_.root()), nullptr));
  if (!resources) return {};
  const xcb_randr_crtc_t *crtcs = xcb_randr_get_screen_resources_current_crtcs(resources.get());
  std::vector<xcb_randr_crtc_t> out;
  for (int i = 0; i < xcb_randr_get_screen_resources_current_crtcs_length(resources.get()); ++i) {
    const Reply<xcb_randr_get_crtc_info_reply_t> info(xcb_randr_get_crtc_info_reply(
        x_.conn(), xcb_randr_get_crtc_info(x_.conn(), crtcs[i], resources->config_timestamp),
        nullptr));
    if (info && info->mode != XCB_NONE) out.push_back(crtcs[i]);
  }
  return out;
}

NightLight::Ramps NightLight::read(xcb_randr_crtc_t crtc) const {
  const Reply<xcb_randr_get_crtc_gamma_reply_t> gamma(xcb_randr_get_crtc_gamma_reply(
      x_.conn(), xcb_randr_get_crtc_gamma(x_.conn(), crtc), nullptr));
  if (!gamma) return {};
  const auto part = [&](const std::uint16_t *from, int count) {
    return std::vector<std::uint16_t>(from, from + count);
  };
  return {part(xcb_randr_get_crtc_gamma_red(gamma.get()),
               xcb_randr_get_crtc_gamma_red_length(gamma.get())),
          part(xcb_randr_get_crtc_gamma_green(gamma.get()),
               xcb_randr_get_crtc_gamma_green_length(gamma.get())),
          part(xcb_randr_get_crtc_gamma_blue(gamma.get()),
               xcb_randr_get_crtc_gamma_blue_length(gamma.get()))};
}

void NightLight::write(xcb_randr_crtc_t crtc, const Ramps &r) const {
  if (r.red.empty()) return;  // this one has no gamma
  xcb_randr_set_crtc_gamma(x_.conn(), crtc, static_cast<std::uint16_t>(r.red.size()), r.red.data(),
                           r.green.data(), r.blue.data());
}

NightLight::Ramps NightLight::warmed(const Ramps &ramps) const {
  const Warmth w = warmth(kelvin_);
  return {scaled(ramps.red, w.red), scaled(ramps.green, w.green), scaled(ramps.blue, w.blue)};
}

void NightLight::apply() {
  for (const xcb_randr_crtc_t crtc : lit()) {
    auto it = before_.find(crtc);
    if (it == before_.end()) {
      Ramps now = read(crtc);
      const std::vector<std::uint16_t> straight = straight_ramp(now.red.size());
      const Ramps neutral{straight, straight, straight};
      const Ramps warm = warmed(neutral);
      const auto similar = [](const Ramps &a, const Ramps &b) {
        return close_to(a.red, b.red) && close_to(a.green, b.green) && close_to(a.blue, b.blue);
      };
      const auto dark = [](const std::vector<std::uint16_t> &r) { return r.empty() || r.back() == 0; };
      // Already warm from one of us that crashed: then what was before is lost.
      // All dark is what some servers say as long as nobody has set any.
      if (similar(now, warm) || (dark(now.red) && dark(now.green) && dark(now.blue))) now = neutral;
      it = before_.emplace(crtc, std::move(now)).first;
    }
    write(crtc, warmed(it->second));
  }
}

void NightLight::on_event(int, void *data) {
  auto *self = static_cast<NightLight *>(data);
  bool changed = false;
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(self->x_.conn())}) {
    constexpr std::uint8_t kSentBit = 0x80;
    const int type = event->response_type & ~kSentBit;
    if (type == self->first_event_ + XCB_RANDR_SCREEN_CHANGE_NOTIFY ||
        type == self->first_event_ + XCB_RANDR_NOTIFY)
      changed = true;
  }
  if (!self->x_.ok()) {  // the X server is gone; the toolkit's connection ends us
    Ntk::remove_fd(xcb_get_file_descriptor(self->x_.conn()));
    self->usable_ = false;
    return;
  }
  if (changed && self->on_) {
    self->apply();
    xcb_flush(self->x_.conn());
  }
}

}  // namespace nde
