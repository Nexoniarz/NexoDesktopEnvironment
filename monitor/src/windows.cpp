// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "windows.hpp"

#include <xcb/res.h>

#include <algorithm>
#include <array>
#include <optional>

namespace nexo {

namespace {

constexpr auto kPatience = std::chrono::seconds(5);
constexpr std::uint32_t kMostWindows = 4096;

}  // namespace

Windows::Windows() {
  if (!x_.ok()) return;
  // Programs send their answers to the root window.
  const std::uint32_t events = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
  xcb_change_window_attributes(x_.conn(), x_.root(), XCB_CW_EVENT_MASK, &events);
  const xcb_query_extension_reply_t *resources = xcb_get_extension_data(x_.conn(), &xcb_res_id);
  if (!resources || !resources->present) return;
  const nde::Reply<xcb_res_query_version_reply_t> version(xcb_res_query_version_reply(
      x_.conn(), xcb_res_query_version(x_.conn(), XCB_RES_MAJOR_VERSION, XCB_RES_MINOR_VERSION), nullptr));
  constexpr unsigned kMinor = 2;  // the first that knows about processes
  has_resources_ = version && (version->server_major > 1 || (version->server_major == 1 && version->server_minor >= kMinor));
}

// The X server knows it for certain. What programs say about themselves is another number in a
// sandbox, and one of another computer with those that run there.
pid_t Windows::process_of(xcb_window_t id) const {
  if (has_resources_) {
    const xcb_res_client_id_spec_t wanted{id, XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID};
    const nde::Reply<xcb_res_query_client_ids_reply_t> reply(
        xcb_res_query_client_ids_reply(x_.conn(), xcb_res_query_client_ids(x_.conn(), 1, &wanted), nullptr));
    if (!reply) return 0;
    for (auto it = xcb_res_query_client_ids_ids_iterator(reply.get()); it.rem > 0; xcb_res_client_id_value_next(&it))
      if (it.data->spec.mask & XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID && xcb_res_client_id_value_value_length(it.data) > 0)
        return static_cast<pid_t>(*xcb_res_client_id_value_value(it.data));
    return 0;
  }
  const auto pid = x_.values(id, x_.atom("_NET_WM_PID"), XCB_ATOM_CARDINAL, 1);
  return pid.empty() ? 0 : static_cast<pid_t>(pid[0]);
}

Windows::Window Windows::learn(xcb_window_t id, const nde::Apps &apps) const {
  constexpr std::uint32_t kMost = 32;
  Window out;
  // Panels and the background are no programs people see as such.
  for (const std::uint32_t type : x_.values(id, x_.atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM, kMost))
    if (type == x_.atom("_NET_WM_WINDOW_TYPE_DOCK") || type == x_.atom("_NET_WM_WINDOW_TYPE_DESKTOP")) return out;
  out.pid = process_of(id);
  const auto names = x_.class_of(id);
  if (const nde::App *app = apps.of_window({names.name, names.instance})) {
    out.shown.name = app->name;
    out.shown.icon = app->icon;
  } else {
    out.shown.name = names.name;
  }
  const auto protocols = x_.values(id, x_.atom("WM_PROTOCOLS"), XCB_ATOM_ATOM, kMost);
  out.can_answer = std::ranges::find(protocols, x_.atom("_NET_WM_PING")) != protocols.end();
  return out;
}

void Windows::hear() {
  constexpr std::uint8_t kType = 0x7f;  // without the mark of sent events
  while (const nde::Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) {
    if ((event->response_type & kType) != XCB_CLIENT_MESSAGE) continue;
    const auto &message = reinterpret_cast<const xcb_client_message_event_t &>(*event);  // as its type says
    if (message.format != 32 || message.type != x_.atom("WM_PROTOCOLS") || message.data.data32[0] != x_.atom("_NET_WM_PING")) continue;
    if (const auto it = windows_.find(message.data.data32[2]); it != windows_.end()) it->second.asked.reset();
  }
}

std::map<pid_t, Shown> Windows::look(const nde::Apps &apps) {
  std::map<pid_t, Shown> out;
  if (!x_.ok()) return out;
  hear();
  const auto now = Clock::now();
  const auto list = x_.values(x_.root(), x_.atom("_NET_CLIENT_LIST"), XCB_ATOM_WINDOW, kMostWindows);
  std::erase_if(windows_, [&list](const auto &entry) { return std::ranges::find(list, entry.first) == list.end(); });
  for (const xcb_window_t id : list) {
    const auto [it, is_new] = windows_.try_emplace(id);
    Window &window = it->second;
    if (is_new) window = learn(id, apps);
    if (window.pid <= 0) continue;
    window.shown.hangs = window.asked && now - *window.asked > kPatience;
    if (window.can_answer && !window.asked) {
      xcb_client_message_event_t ask{};
      ask.response_type = XCB_CLIENT_MESSAGE;
      ask.format = 32;
      ask.window = id;
      ask.type = x_.atom("WM_PROTOCOLS");
      ask.data.data32[0] = x_.atom("_NET_WM_PING");
      ask.data.data32[1] = XCB_CURRENT_TIME;
      ask.data.data32[2] = id;
      xcb_send_event(x_.conn(), 0, id, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char *>(&ask));
      window.asked = now;
    }
    Shown &shown = out.try_emplace(window.pid, window.shown).first->second;
    shown.hangs = shown.hangs || window.shown.hangs;
  }
  xcb_flush(x_.conn());
  return out;
}

void Windows::keep_above(xcb_window_t window, bool on) const {
  constexpr std::uint32_t kFromPager = 2;
  x_.ask(window, x_.atom("_NET_WM_STATE"), {on ? 1U : 0U, x_.atom("_NET_WM_STATE_ABOVE"), 0, kFromPager, 0});
  xcb_flush(x_.conn());
}

bool Windows::close(const std::set<pid_t> &processes) {
  bool any = false;
  constexpr std::uint32_t kFromPager = 2;  // the user wants it, not the program
  for (const auto &[id, window] : windows_) {
    if (!processes.contains(window.pid)) continue;
    x_.ask(id, x_.atom("_NET_CLOSE_WINDOW"), {XCB_CURRENT_TIME, kFromPager, 0, 0, 0});
    any = true;
  }
  if (any) xcb_flush(x_.conn());
  return any;
}

}  // namespace nexo
