// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Waiting for programs: one that should close may hang (_NET_WM_PING), and one
// that is resized shouldn't get sizes faster than it can draw (_NET_WM_SYNC_REQUEST).
#include <xcb/sync.h>

#include <algorithm>
#include <cstdint>

#include "wm.hpp"

namespace nexowm {

namespace {

constexpr auto kTimeToAnswer = std::chrono::seconds(5);
constexpr auto kTimeToDraw = std::chrono::milliseconds(400);

xcb_sync_int64_t split(std::int64_t v) {
  constexpr unsigned kHalf = 32;
  const auto bits = static_cast<std::uint64_t>(v);
  return {static_cast<std::int32_t>(bits >> kHalf), static_cast<std::uint32_t>(bits)};
}

}  // namespace

void Wm::ask_for_life(Client &c) {
  if (!c.answers_ping || c.answer_by) return;
  c.answer_by = Clock::now() + kTimeToAnswer;
  send_protocol(c, x_.atoms()._NET_WM_PING, server_time(), c.window);
}

void Wm::on_answer(Client &c) {
  c.answer_by.reset();
  if (!c.hangs) return;
  c.hangs = false;
  c.needs_redraw = true;
}

void Wm::watch_sync() {
  if (!x_.has_extension(&xcb_sync_id)) return;
  const Reply<xcb_sync_initialize_reply_t> version(xcb_sync_initialize_reply(
      x_, xcb_sync_initialize(x_, XCB_SYNC_MAJOR_VERSION, XCB_SYNC_MINOR_VERSION), nullptr));
  if (version) sync_event_ = xcb_get_extension_data(x_, &xcb_sync_id)->first_event;
}

// The program raises its counter to the number it was given when it has drawn. An alarm
// tells us of that; it goes off once for each time it is set.
void Wm::read_sync_counter(Client &c) {
  drop_sync_counter(c);
  if (sync_event_ == 0 || !c.announces_drawing) return;
  const auto counters = x_.cardinals(c.window, x_.atoms()._NET_WM_SYNC_REQUEST_COUNTER, XCB_ATOM_CARDINAL, 1);
  if (counters.empty() || counters[0] == XCB_NONE) return;
  c.sync_counter = counters[0];
  c.sync_value = 0;
  xcb_sync_set_counter(x_, c.sync_counter, split(0));
}

void Wm::drop_sync_counter(Client &c) {
  if (c.sync_alarm != XCB_NONE) xcb_sync_destroy_alarm(x_, c.sync_alarm);
  c.sync_alarm = c.sync_counter = XCB_NONE;
  c.draw_by.reset();
}

// Before the new size is sent.
void Wm::ask_for_drawing(Client &c) {
  if (c.sync_counter == XCB_NONE || c.draws_late) return;
  const xcb_sync_int64_t value = split(++c.sync_value);
  xcb_sync_create_alarm_value_list_t alarm{};
  alarm.value = value;
  alarm.testType = XCB_SYNC_TESTTYPE_POSITIVE_COMPARISON;
  alarm.delta = split(0);  // not again by itself
  alarm.events = 1;
  if (c.sync_alarm == XCB_NONE) {
    alarm.counter = c.sync_counter;
    c.sync_alarm = xcb_generate_id(x_);
    xcb_sync_create_alarm_aux(x_, c.sync_alarm,
                              XCB_SYNC_CA_COUNTER | XCB_SYNC_CA_VALUE | XCB_SYNC_CA_TEST_TYPE |
                                  XCB_SYNC_CA_DELTA | XCB_SYNC_CA_EVENTS,
                              &alarm);
  } else {
    xcb_sync_change_alarm_value_list_t next{};
    next.value = value;
    xcb_sync_change_alarm_aux(x_, c.sync_alarm, XCB_SYNC_CA_VALUE, &next);
  }
  send_protocol(c, x_.atoms()._NET_WM_SYNC_REQUEST, server_time(), value.lo, static_cast<std::uint32_t>(value.hi));
  c.draw_by = Clock::now() + kTimeToDraw;
}

bool Wm::on_sync_event(const xcb_generic_event_t &event) {
  constexpr std::uint8_t kSentEvent = 0x80;
  if (sync_event_ == 0 || (event.response_type & ~kSentEvent) != sync_event_ + XCB_SYNC_ALARM_NOTIFY) return false;
  const auto &e = reinterpret_cast<const xcb_sync_alarm_notify_event_t &>(event);  // xcb's way, as in events.cpp
  const xcb_sync_int64_t now = e.counter_value;
  for (const auto &c : clients_) {
    if (c->sync_alarm != e.alarm || e.alarm == XCB_NONE) continue;
    const xcb_sync_int64_t wanted = split(c->sync_value);
    if (now.hi > wanted.hi || (now.hi == wanted.hi && now.lo >= wanted.lo)) c->draw_by.reset();
  }
  return true;
}

int Wm::time_to_wait() const {
  std::optional<Clock::time_point> next;
  for (const auto &c : clients_)
    for (const auto &by : {c->answer_by, c->draw_by})
      if (by && (!next || *by < *next)) next = by;
  if (!next) return -1;
  // Rounded up, or we would wake too early and wait for nothing again and again.
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(*next - Clock::now());
  return static_cast<int>(std::max<std::chrono::milliseconds::rep>(left.count(), 0));
}

void Wm::lose_patience() {
  const auto now = Clock::now();
  for (const auto &c : clients_) {
    if (c->draw_by && *c->draw_by <= now) {
      c->draw_by.reset();
      c->draws_late = true;  // no more waiting until the next time it is resized
    }
    if (!c->answer_by || *c->answer_by > now) continue;
    c->answer_by.reset();
    c->hangs = true;
    c->needs_redraw = true;
  }
}

}  // namespace nexowm
