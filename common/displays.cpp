// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "displays.hpp"

#include <xcb/randr.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace nde {

namespace {

using Resources = Reply<xcb_randr_get_screen_resources_current_reply_t>;

Resources resources_of(xcb_connection_t *conn, xcb_window_t root) {
  return Resources(xcb_randr_get_screen_resources_current_reply(
      conn, xcb_randr_get_screen_resources_current(conn, root), nullptr));
}

int millihertz(const xcb_randr_mode_info_t &mode) {
  double lines = mode.vtotal;
  if (mode.mode_flags & XCB_RANDR_MODE_FLAG_DOUBLE_SCAN) lines *= 2;
  if (mode.mode_flags & XCB_RANDR_MODE_FLAG_INTERLACE) lines /= 2;
  const double dots = lines * mode.htotal;
  constexpr double kMilli = 1000, kMost = 1e9;
  return dots > 0 ? static_cast<int>(std::min(std::lround(mode.dot_clock * kMilli / dots), std::lround(kMost))) : 0;
}

int turn_of(std::uint16_t rotation) {
  if (rotation & XCB_RANDR_ROTATION_ROTATE_90) return 90;
  if (rotation & XCB_RANDR_ROTATION_ROTATE_180) return 180;
  if (rotation & XCB_RANDR_ROTATION_ROTATE_270) return 270;
  return 0;
}

std::uint16_t rotation_of(int turn) {
  switch (turn) {
    case 90: return XCB_RANDR_ROTATION_ROTATE_90;
    case 180: return XCB_RANDR_ROTATION_ROTATE_180;
    case 270: return XCB_RANDR_ROTATION_ROTATE_270;
    default: return XCB_RANDR_ROTATION_ROTATE_0;
  }
}

}  // namespace

Displays::Displays() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *randr = xcb_get_extension_data(x_.conn(), &xcb_randr_id);
  if (!randr || !randr->present) return;
  const Reply<xcb_randr_query_version_reply_t> version(
      xcb_randr_query_version_reply(x_.conn(), xcb_randr_query_version(x_.conn(), 1, 3), nullptr));
  usable_ = version && (version->major_version > 1 || version->minor_version >= 3);
}

std::vector<Display> Displays::read() const {
  std::vector<Display> out;
  if (!usable_) return out;
  const Resources all = resources_of(x_.conn(), x_.root());
  if (!all) return out;
  const Reply<xcb_randr_get_output_primary_reply_t> primary(xcb_randr_get_output_primary_reply(
      x_.conn(), xcb_randr_get_output_primary(x_.conn(), x_.root()), nullptr));
  std::vector<DisplayMode> modes;
  for (auto it = xcb_randr_get_screen_resources_current_modes_iterator(all.get()); it.rem;
       xcb_randr_mode_info_next(&it))
    modes.push_back({it.data->id, it.data->width, it.data->height, millihertz(*it.data)});
  const xcb_randr_output_t *outputs = xcb_randr_get_screen_resources_current_outputs(all.get());
  for (int i = 0; i < xcb_randr_get_screen_resources_current_outputs_length(all.get()); ++i) {
    const Reply<xcb_randr_get_output_info_reply_t> info(xcb_randr_get_output_info_reply(
        x_.conn(), xcb_randr_get_output_info(x_.conn(), outputs[i], all->config_timestamp), nullptr));
    if (!info || info->connection == XCB_RANDR_CONNECTION_DISCONNECTED) continue;
    Display d;
    d.name.assign(reinterpret_cast<const char *>(xcb_randr_get_output_info_name(info.get())),
                  static_cast<std::size_t>(xcb_randr_get_output_info_name_length(info.get())));
    const xcb_randr_mode_t *own = xcb_randr_get_output_info_modes(info.get());
    for (int k = 0; k < xcb_randr_get_output_info_modes_length(info.get()); ++k) {
      const auto mode = std::ranges::find(modes, own[k], &DisplayMode::id);
      // Many monitors list the same one more than once.
      if (mode != modes.end() && std::ranges::none_of(d.modes, [&](const DisplayMode &m) {
            return m.width == mode->width && m.height == mode->height && m.millihertz == mode->millihertz;
          }))
        d.modes.push_back(*mode);
    }
    if (d.modes.empty()) continue;
    d.mode = d.modes.front();
    if (info->crtc != XCB_NONE) {
      const Reply<xcb_randr_get_crtc_info_reply_t> crtc(xcb_randr_get_crtc_info_reply(
          x_.conn(), xcb_randr_get_crtc_info(x_.conn(), info->crtc, all->config_timestamp), nullptr));
      const auto mode = crtc ? std::ranges::find(modes, crtc->mode, &DisplayMode::id) : modes.end();
      if (mode != modes.end()) {
        d.on = true;
        d.x = crtc->x;
        d.y = crtc->y;
        d.turn = turn_of(crtc->rotation);
        d.mode = *mode;
      }
    }
    d.primary = d.on && primary && primary->output == outputs[i];
    out.push_back(std::move(d));
  }
  return out;
}

bool Displays::apply(std::vector<Display> wanted) const {
  if (!usable_ || std::ranges::none_of(wanted, &Display::on)) return false;
  settle(wanted);
  const std::vector<Display> before = read();
  if (displays_text(before) == displays_text(wanted)) return true;
  if (configure(wanted)) return true;
  configure(before);
  return false;
}

bool Displays::configure(const std::vector<Display> &wanted) const {
  xcb_connection_t *const c = x_.conn();
  const Resources all = resources_of(c, x_.root());
  const Reply<xcb_randr_get_screen_size_range_reply_t> range(
      xcb_randr_get_screen_size_range_reply(c, xcb_randr_get_screen_size_range(c, x_.root()), nullptr));
  if (!all || !range) return false;

  int width = 1, height = 1;
  for (const Display &d : wanted)
    if (d.on) {
      width = std::max(width, d.x + d.width());
      height = std::max(height, d.y + d.height());
    }
  if (width > range->max_width || height > range->max_height) return false;
  width = std::max<int>(width, range->min_width);
  height = std::max<int>(height, range->min_height);

  // Each monitor gets something to draw it: what it has, or one that is free.
  struct Plan {
    const Display *display;
    xcb_randr_output_t output;
    xcb_randr_crtc_t crtc;
    std::vector<xcb_randr_crtc_t> possible;
  };
  std::vector<Plan> plans;
  std::set<xcb_randr_crtc_t> taken;
  xcb_randr_output_t primary = XCB_NONE;
  const xcb_randr_output_t *outputs = xcb_randr_get_screen_resources_current_outputs(all.get());
  for (int i = 0; i < xcb_randr_get_screen_resources_current_outputs_length(all.get()); ++i) {
    const Reply<xcb_randr_get_output_info_reply_t> info(
        xcb_randr_get_output_info_reply(c, xcb_randr_get_output_info(c, outputs[i], all->config_timestamp), nullptr));
    if (!info) continue;
    const std::string name(reinterpret_cast<const char *>(xcb_randr_get_output_info_name(info.get())),
                           static_cast<std::size_t>(xcb_randr_get_output_info_name_length(info.get())));
    const auto it = std::ranges::find(wanted, name, &Display::name);
    if (it == wanted.end() || !it->on) continue;
    const xcb_randr_crtc_t *crtcs = xcb_randr_get_output_info_crtcs(info.get());
    Plan plan{&*it, outputs[i], XCB_NONE, {crtcs, crtcs + xcb_randr_get_output_info_crtcs_length(info.get())}};
    if (info->crtc != XCB_NONE && taken.insert(info->crtc).second) plan.crtc = info->crtc;
    if (it->primary) primary = outputs[i];
    plans.push_back(std::move(plan));
  }
  for (Plan &plan : plans) {
    if (plan.crtc != XCB_NONE) continue;
    const auto free = std::ranges::find_if(plan.possible, [&](xcb_randr_crtc_t id) { return !taken.contains(id); });
    if (free == plan.possible.end()) return false;
    plan.crtc = *free;
    taken.insert(*free);
  }

  // Nobody should see, or draw for, what is in between.
  xcb_grab_server(c);
  const auto set = [&](xcb_randr_crtc_t crtc, int x, int y, xcb_randr_mode_t mode, std::uint16_t rotation,
                       std::uint32_t count, const xcb_randr_output_t *list) {
    const Reply<xcb_randr_set_crtc_config_reply_t> reply(xcb_randr_set_crtc_config_reply(
        c, xcb_randr_set_crtc_config(c, crtc, XCB_CURRENT_TIME, all->config_timestamp, static_cast<std::int16_t>(x),
                                     static_cast<std::int16_t>(y), mode, rotation, count, list), nullptr));
    return reply && reply->status == XCB_RANDR_SET_CONFIG_SUCCESS;
  };
  bool good = true;
  // All off that change, as the screen can't become smaller than what is shown.
  const xcb_randr_crtc_t *crtcs = xcb_randr_get_screen_resources_current_crtcs(all.get());
  for (int i = 0; i < xcb_randr_get_screen_resources_current_crtcs_length(all.get()); ++i) {
    const Reply<xcb_randr_get_crtc_info_reply_t> now(
        xcb_randr_get_crtc_info_reply(c, xcb_randr_get_crtc_info(c, crtcs[i], all->config_timestamp), nullptr));
    if (!now || now->mode == XCB_NONE) continue;
    const auto plan = std::ranges::find(plans, crtcs[i], &Plan::crtc);
    const bool same = plan != plans.end() && now->mode == plan->display->mode.id && now->x == plan->display->x &&
                      now->y == plan->display->y && turn_of(now->rotation) == plan->display->turn;
    if (!same) good = set(crtcs[i], 0, 0, XCB_NONE, XCB_RANDR_ROTATION_ROTATE_0, 0, nullptr) && good;
  }
  // Programs take the size of text from this: as large as at 96 dots an inch.
  constexpr double kMillimetres = 25.4 / 96;
  xcb_randr_set_screen_size(c, x_.root(), static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height),
                            static_cast<std::uint32_t>(std::lround(width * kMillimetres)),
                            static_cast<std::uint32_t>(std::lround(height * kMillimetres)));
  for (const Plan &plan : plans)
    good = set(plan.crtc, plan.display->x, plan.display->y, plan.display->mode.id, rotation_of(plan.display->turn), 1,
               &plan.output) && good;
  xcb_randr_set_output_primary(c, x_.root(), primary);
  xcb_ungrab_server(c);
  xcb_flush(c);
  return good;
}

}  // namespace nde
