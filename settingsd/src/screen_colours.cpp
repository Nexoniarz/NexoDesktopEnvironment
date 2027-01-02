// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "screen_colours.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdio>

#include "colour_profile.hpp"
#include "warmth.hpp"

namespace nde {

ScreenColours::ScreenColours() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *randr = xcb_get_extension_data(x_.conn(), &xcb_randr_id);
  if (!randr || !randr->present) return;
  const Reply<xcb_randr_query_version_reply_t> version(xcb_randr_query_version_reply(
      x_.conn(), xcb_randr_query_version(x_.conn(), 1, 5), nullptr));
  if (!version || (version->major_version == 1 && version->minor_version < 3)) return;
  usable_ = true;
  first_event_ = randr->first_event;
  // A monitor that comes, or gets another resolution, has its own light again.
  xcb_randr_select_input(x_.conn(), x_.root(),
                         XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE | XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE);
  xcb_flush(x_.conn());
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_event, this);
}

ScreenColours::~ScreenColours() {
  if (!usable_) return;
  Ntk::remove_fd(xcb_get_file_descriptor(x_.conn()));
  show({});
  // An answer means that the server has read it all: what is still on its way
  // is lost when a connection closes with events nobody has read.
  const Reply<xcb_get_input_focus_reply_t> synced(
      xcb_get_input_focus_reply(x_.conn(), xcb_get_input_focus(x_.conn()), nullptr));
}

void ScreenColours::show(const Wanted &wanted) {
  if (!usable_) return;
  on_ = wanted.warm;
  kelvin_ = wanted.kelvin;
  read_profiles(wanted.profiles);
  apply();
}

void ScreenColours::read_profiles(const std::map<std::string, std::string> &files) {
  std::erase_if(profiles_, [&](const auto &known) {
    const auto it = files.find(known.first);
    return it == files.end() || it->second != known.second.file;
  });
  for (const auto &[monitor, file] : files) {
    if (profiles_.contains(monitor)) continue;
    std::optional<std::string> bytes = load_colour_profile(file);
    std::optional<ColourProfile> profile = bytes ? read_colour_profile(*bytes) : std::nullopt;
    if (profile) profiles_[monitor] = {file, std::move(*bytes), std::move(profile->curves)};
    else std::fprintf(stderr, "nexo-settingsd: the colour profile of %s can't be used\n", monitor.c_str());
  }
}

std::vector<ScreenColours::Monitor> ScreenColours::lit() const {
  const Reply<xcb_randr_get_screen_resources_current_reply_t> resources(
      xcb_randr_get_screen_resources_current_reply(
          x_.conn(), xcb_randr_get_screen_resources_current(x_.conn(), x_.root()), nullptr));
  if (!resources) return {};
  const Reply<xcb_randr_get_output_primary_reply_t> primary(xcb_randr_get_output_primary_reply(
      x_.conn(), xcb_randr_get_output_primary(x_.conn(), x_.root()), nullptr));
  const xcb_randr_crtc_t *crtcs = xcb_randr_get_screen_resources_current_crtcs(resources.get());
  std::vector<Monitor> out;
  for (int i = 0; i < xcb_randr_get_screen_resources_current_crtcs_length(resources.get()); ++i) {
    const Reply<xcb_randr_get_crtc_info_reply_t> info(xcb_randr_get_crtc_info_reply(
        x_.conn(), xcb_randr_get_crtc_info(x_.conn(), crtcs[i], resources->config_timestamp),
        nullptr));
    if (!info || info->mode == XCB_NONE || xcb_randr_get_crtc_info_outputs_length(info.get()) == 0) continue;
    Monitor monitor{crtcs[i], xcb_randr_get_crtc_info_outputs(info.get())[0], {}};
    const Reply<xcb_randr_get_output_info_reply_t> output(xcb_randr_get_output_info_reply(
        x_.conn(), xcb_randr_get_output_info(x_.conn(), monitor.output, resources->config_timestamp), nullptr));
    if (output)
      monitor.name.assign(reinterpret_cast<const char *>(xcb_randr_get_output_info_name(output.get())),
                          static_cast<std::size_t>(xcb_randr_get_output_info_name_length(output.get())));
    // The main one is the first of Xinerama's screens, whose numbers programs use.
    if (primary && primary->output == monitor.output) out.insert(out.begin(), std::move(monitor));
    else out.push_back(std::move(monitor));
  }
  return out;
}

ScreenColours::Ramps ScreenColours::read(xcb_randr_crtc_t crtc) const {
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

void ScreenColours::write(xcb_randr_crtc_t crtc, const Ramps &ramps) const {
  const auto &[red, green, blue] = ramps;
  if (red.empty() || green.size() != red.size() || blue.size() != red.size()) return;  // this one has no gamma
  xcb_randr_set_crtc_gamma(x_.conn(), crtc, static_cast<std::uint16_t>(red.size()), red.data(), green.data(), blue.data());
}

ScreenColours::Ramps ScreenColours::warmed(const Ramps &ramps) const {
  const Warmth w = warmth(kelvin_);
  return {scaled(ramps[0], w.red), scaled(ramps[1], w.green), scaled(ramps[2], w.blue)};
}

// The ramps may still be ours, from a time that ended with a crash: what was before is lost then.
ScreenColours::Ramps ScreenColours::without_ours(Ramps now, const Ramps *curves) const {
  const std::vector<std::uint16_t> straight = straight_ramp(now[0].size());
  const Ramps neutral{straight, straight, straight};
  const auto is = [&now](const Ramps &other) { return std::ranges::equal(now, other, close_to); };
  // All dark is what some servers say as long as nobody has set any.
  if (std::ranges::all_of(now, [](const auto &ramp) { return ramp.empty() || ramp.back() == 0; }) || is(warmed(neutral)) ||
      (curves && (is(*curves) || is(warmed(*curves)))))
    return neutral;
  return now;
}

void ScreenColours::apply() {
  const std::vector<Monitor> monitors = lit();
  for (const Monitor &monitor : monitors) apply_to(monitor);
  tell_programs(monitors);
  xcb_flush(x_.conn());
}

void ScreenColours::apply_to(const Monitor &monitor) {
  const auto profile = profiles_.find(monitor.name);
  const bool calibrated = profile != profiles_.end() && !profile->second.curves[0].empty();
  auto before = before_.find(monitor.crtc);
  if (!on_ && !calibrated) {
    if (before == before_.end()) return;  // it was never touched
    write(monitor.crtc, before->second);
    before_.erase(before);
    return;
  }
  Ramps now;
  if (before == before_.end()) now = read(monitor.crtc);
  const std::size_t size = before == before_.end() ? now[0].size() : before->second[0].size();
  Ramps curves;
  if (calibrated)
    std::ranges::transform(profile->second.curves, curves.begin(), [size](const auto &curve) { return resampled(curve, size); });
  if (before == before_.end())
    before = before_.emplace(monitor.crtc, without_ours(std::move(now), calibrated ? &curves : nullptr)).first;
  const Ramps &plain = calibrated ? curves : before->second;
  write(monitor.crtc, on_ ? warmed(plain) : plain);
}

// "ICC Profiles In X": a property of the root window for each screen of Xinerama, the
// first without a number. Newer programs look at the output.
void ScreenColours::tell_programs(const std::vector<Monitor> &lit) {
  const std::string kProperty = "_ICC_PROFILE";
  std::map<Place, std::string> wanted;
  for (std::size_t i = 0; i < lit.size(); ++i) {
    const auto profile = profiles_.find(lit[i].name);
    if (profile == profiles_.end()) continue;
    wanted[{XCB_NONE, i == 0 ? kProperty : kProperty + "_" + std::to_string(i)}] = profile->second.bytes;
    wanted[{lit[i].output, kProperty}] = profile->second.bytes;
  }
  for (const auto &[place, bytes] : told_) {
    if (wanted.contains(place)) continue;
    const xcb_atom_t atom = x_.atom(place.second.c_str());
    if (place.first == XCB_NONE) xcb_delete_property(x_.conn(), x_.root(), atom);
    else xcb_randr_delete_output_property(x_.conn(), place.first, atom);
  }
  // Longer requests than the server takes would end the connection.
  constexpr std::size_t kUnit = 4, kRequest = 64;
  const std::size_t most = static_cast<std::size_t>(xcb_get_maximum_request_length(x_.conn())) * kUnit - kRequest;
  constexpr std::uint8_t kBytes = 8;
  for (const auto &[place, bytes] : wanted) {
    const auto told = told_.find(place);
    if (bytes.size() > most || (told != told_.end() && told->second == bytes)) continue;
    const xcb_atom_t atom = x_.atom(place.second.c_str());
    const auto size = static_cast<std::uint32_t>(bytes.size());
    if (place.first == XCB_NONE)
      xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, x_.root(), atom, XCB_ATOM_CARDINAL, kBytes, size, bytes.data());
    else
      xcb_randr_change_output_property(x_.conn(), place.first, atom, XCB_ATOM_CARDINAL, kBytes, XCB_PROP_MODE_REPLACE, size, bytes.data());
  }
  told_ = std::move(wanted);
}

void ScreenColours::on_event(int, void *data) {
  auto *self = static_cast<ScreenColours *>(data);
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
  if (changed && (self->on_ || !self->profiles_.empty())) self->apply();
}

}  // namespace nde
