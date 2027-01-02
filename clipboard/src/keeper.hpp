// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// X11's clipboard is a promise: what was copied is gone when its program ends. This takes a
// copy of it, and hands it out once the program has ended.
#pragma once

#include <xcb/xfixes.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "history.hpp"
#include "item.hpp"
#include "x11.hpp"

namespace nde {

class Keeper {
 public:
  Keeper();

  bool ok() const { return x_.ok(); }
  bool is_manager() const { return manager_; }  // false once another one is
  int fd() const { return xcb_get_file_descriptor(x_.conn()); }
  // Handles what has come.
  void work();
  int time_to_wait() const;  // milliseconds until work() is needed without an event, or -1

  // When a program has copied something, and we have all of it.
  void on_copied(std::function<void(const Items &)> told) { on_copied_ = std::move(told); }
  // When what we had was removed from the clipboard on purpose.
  void on_emptied(std::function<void(const Items &)> told) { on_emptied_ = std::move(told); }
  // Puts it on the clipboard. `time` is that of what the user did.
  bool offer(const Items &items, xcb_timestamp_t time);
  Targets targets() const;  // by which one sees what something is

 private:
  using Clock = std::chrono::steady_clock;

  // What is being asked of the program that has the clipboard.
  struct Copying {
    std::deque<xcb_atom_t> left;  // targets, after the one asked for now
    Item now;
    xcb_atom_t property = XCB_ATOM_NONE;  // where it is to come
    xcb_timestamp_t time = XCB_CURRENT_TIME;
    bool in_pieces = false;
    bool everything = false;  // the program asked us to keep all it has
    Clock::time_point give_up;
  };
  // What is too large for one request goes out piece by piece.
  struct Sending {
    xcb_window_t to = XCB_WINDOW_NONE;
    xcb_atom_t property = XCB_ATOM_NONE;
    std::shared_ptr<const Item> item;
    std::size_t sent = 0;
    Clock::time_point give_up;
  };

  void handle(const xcb_generic_event_t &event);
  void on_owner(const xcb_xfixes_selection_notify_event_t &event);
  void copy(xcb_timestamp_t time, bool everything);
  void ask_next();
  void on_part(const xcb_selection_notify_event_t &event);
  void on_property(const xcb_property_notify_event_t &event);
  bool read_property(bool &pieces);  // false: it is of no use
  void choose_targets();
  void copied();
  void on_request(const xcb_selection_request_event_t &request);
  bool hand_out(const xcb_selection_request_event_t &request, xcb_atom_t property);
  void answer(const xcb_selection_request_event_t &request, xcb_atom_t property) const;
  void send_piece(Sending &sending);
  std::size_t largest_piece() const;
  std::size_t size() const;

  X11 x_;
  xcb_window_t window_ = XCB_WINDOW_NONE;
  xcb_atom_t clipboard_, manager_selection_, targets_, multiple_, timestamp_, save_targets_, incr_, null_, secret_;
  std::uint8_t fixes_event_ = 0;
  bool manager_ = false;
  bool ours_ = false;
  bool secret_now_ = false;  // on the clipboard is what a password manager put there
  xcb_timestamp_t since_ = XCB_CURRENT_TIME;
  Items kept_;
  std::function<void(const Items &)> on_copied_, on_emptied_;
  std::optional<Copying> copying_;
  unsigned number_ = 0;  // of the last property used
  std::vector<xcb_selection_request_event_t> waiting_;  // programs that end when we have it all
  std::vector<Sending> sending_;
};

}  // namespace nde
