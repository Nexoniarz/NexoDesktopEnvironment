// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "center.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <utility>

#include "send_cue.hpp"

namespace nde {

namespace {

constexpr int kMargin = 16;        // from the edges of the screen
constexpr int kBetween = 10;
constexpr std::size_t kMaxShown = 4;
constexpr std::size_t kMaxWaiting = 50;  // a program gone wild can't use up the memory
constexpr std::size_t kMaxMissed = 50;
constexpr int kDefaultMs = 6000;
constexpr int kMinMs = 1000;
constexpr int kMaxMs = 60 * 60 * 1000;

}  // namespace

Center::Center() {
  handlers_.can_open = [this](const Popup &p) {
    return p.notification().has_default ||
           windows_.find(p.notification()) != XCB_WINDOW_NONE;
  };
  handlers_.open = [this](Popup &p) { open(p); };
  handlers_.act = [this](Popup &p, const std::string &key) { act(p, key); };
  handlers_.dismiss = [this](Popup &p) { close(p.notification().id, CloseReason::Dismissed); };
  handlers_.attention = [this](Popup &p, bool on) {
    Ntk::remove_timeout(on_timer, &p);
    if (!on) start_timer(p);
  };
  handlers_.moved = [this] { arrange(); };
}

Center::~Center() {
  Ntk::remove_timeout(on_later, this);
  for (Popup *p : shown_) {
    Ntk::remove_timeout(on_timer, p);
    delete p;
  }
}

std::uint32_t Center::notify(Notification n, std::uint32_t replaces) {
  n.when = std::time(nullptr);
  remember_sender(n);
  if (is_muted(n)) {
    const std::uint32_t id = replaces != 0 ? replaces : next_id();
    close_later(id);
    return id;
  }
  if (replaces != 0) {
    if (std::erase_if(missed_, [&](const Notification &m) { return m.id == replaces; }) > 0) missed_changed();
    for (Popup *p : shown_)
      if (p->notification().id == replaces) {
        p->replace(std::move(n));
        if (!p->busy()) start_timer(*p);
        return replaces;
      }
    for (Notification &w : waiting_)
      if (w.id == replaces) {
        n.id = replaces;
        w = std::move(n);
        missed_changed();
        return replaces;
      }
  }
  const std::uint32_t id = n.id = next_id();
  if (waiting_.size() >= kMaxWaiting) {
    const std::uint32_t dropped = waiting_.front().id;
    keep(std::move(waiting_.front()));
    waiting_.pop_front();
    if (bus_) bus_->send_closed(dropped, CloseReason::Undefined);
  }
  waiting_.push_back(std::move(n));
  show_next();
  missed_changed();
  return id;
}

std::uint32_t Center::next_id() {
  if (++last_id_ == 0) ++last_id_;  // 0 means "none"
  return last_id_;
}

// Programs may wait for the end of what they have sent. They learn its number
// from our answer, so it can't end before that.
void Center::close_later(std::uint32_t id) {
  later_.push_back(id);
  Ntk::remove_timeout(on_later, this);
  Ntk::add_timeout(0, on_later, this);
}

void Center::on_later(void *data) {
  auto *self = static_cast<Center *>(data);
  for (const std::uint32_t id : std::exchange(self->later_, {}))
    if (!self->close(id, CloseReason::Undefined) && self->bus_) self->bus_->send_closed(id, CloseReason::Undefined);
}

bool Center::is_muted(const Notification &n) const { return muted_.contains(sender_key(n.desktop_entry, n.app_name)); }

void Center::mute(std::set<std::string> keys) {
  if (keys == muted_) return;
  muted_ = std::move(keys);
  std::erase_if(missed_, [this](const Notification &n) { return is_muted(n); });
  std::vector<std::uint32_t> gone;
  for (const Notification &n : waiting_)
    if (is_muted(n)) gone.push_back(n.id);
  for (const Popup *p : shown_)
    if (is_muted(p->notification())) gone.push_back(p->notification().id);
  for (const std::uint32_t id : gone) close(id, CloseReason::Dismissed);
  missed_changed();
}

// The settings offer to switch off those that have sent something.
void Center::remember_sender(const Notification &n) {
  Sender sender{sender_key(n.desktop_entry, n.app_name), n.app_name};
  if (sender.key.empty() || std::ranges::find(senders_, sender) != senders_.end()) return;
  std::erase_if(senders_, [&](const Sender &s) { return s.key == sender.key; });
  senders_.push_back(std::move(sender));
  constexpr std::size_t kMost = 100;
  if (senders_.size() > kMost) senders_.erase(senders_.begin());
  if (!save_senders(senders_)) std::fputs("nexo-notify: cannot save who has sent notifications\n", stderr);
}

void Center::show_next() {
  while (shown_.size() < kMaxShown) {
    const auto next = std::ranges::find_if(waiting_, [this](const Notification &n) {
      return !quiet_ || n.urgency == Urgency::Critical;
    });
    if (next == waiting_.end()) return;
    auto *popup = new Popup(std::move(*next), handlers_);
    waiting_.erase(next);
    popup->user_data(this);
    // Escape and the like: the window stays until we say so.
    popup->callback([](N_Widget *, void *) {});
    shown_.push_back(popup);
    popup->appear();
    if (!popup->notification().silent) send_cue(Cue::Notice);
    start_timer(*popup);
  }
}

void Center::quiet(bool on) {
  quiet_ = on;
  show_next();
  missed_changed();
}

void Center::arrange() {
  int y = kMargin;
  for (Popup *p : shown_) {
    const int right = kMargin - p->slide();
    if (p->gap_top() != y || p->gap_right() != right) p->gap(0, y, right, 0);
    y += p->h() + kBetween;
  }
}

bool Center::close(std::uint32_t id, CloseReason reason) {
  const auto it = std::ranges::find_if(
      shown_, [id](const Popup *p) { return p->notification().id == id; });
  if (it != shown_.end()) {
    Popup *popup = *it;
    if (reason == CloseReason::Expired) keep(popup->notification());
    shown_.erase(it);
    Ntk::remove_timeout(on_timer, popup);
    popup->hide();
    Ntk::delete_widget(popup);  // later: this may be called by one of its keys
  } else if (std::erase_if(waiting_, [id](const Notification &n) { return n.id == id; }) == 0) {
    return false;
  }
  if (bus_) bus_->send_closed(id, reason);
  show_next();
  arrange();
  missed_changed();
  return true;
}

void Center::open(Popup &popup) {
  const Notification &n = popup.notification();
  if (n.has_default) return act(popup, "default");
  windows_.activate(windows_.find(n));
  close(n.id, CloseReason::Dismissed);
}

void Center::act(Popup &popup, const std::string &key) {
  const std::uint32_t id = popup.notification().id;
  const bool stays = popup.notification().resident;
  tell_program(id, std::string(key), static_cast<std::uint32_t>(n_event_time));
  if (!stays) close(id, CloseReason::Dismissed);
}

void Center::tell_program(std::uint32_t id, const std::string &key, std::uint32_t time) {
  if (!bus_) return;
  // The time of the click, in the form toolkits know from startup
  // notification: with it the window manager lets the program come forward.
  bus_->send_token(id, "nexo-notify-" + std::to_string(getpid()) + "-" + std::to_string(id) +
                           "_TIME" + std::to_string(time));
  bus_->send_action(id, key);
}

void Center::keep(Notification n) {
  if (n.transient || n.urgency == Urgency::Low) return;
  n.picture = {};  // it isn't listed, and is large
  if (missed_.size() >= kMaxMissed) missed_.pop_front();
  missed_.push_back(std::move(n));
}

void Center::missed_changed() {
  if (missed_bus_) missed_bus_->send_changed();
}

std::vector<MissedBus::Entry> Center::missed() const {
  std::vector<MissedBus::Entry> entries;
  for (const Notification &n : missed_) entries.push_back({&n, false});
  for (const Notification &n : waiting_) entries.push_back({&n, true});
  // Many can come in one second.
  std::ranges::sort(entries, {}, [](const MissedBus::Entry &e) { return std::pair{e.notification->when, e.notification->id}; });
  std::ranges::reverse(entries);
  return entries;
}

bool Center::open_missed(std::uint32_t id, std::uint32_t time) {
  const auto is_it = [id](const Notification &n) { return n.id == id; };
  if (const auto it = std::ranges::find_if(waiting_, is_it); it != waiting_.end()) {
    const xcb_window_t window = windows_.find(*it);
    const bool asks = it->has_default;  // its program still knows it, and handles the click itself
    if (asks) tell_program(id, "default", time);
    else if (window != XCB_WINDOW_NONE) windows_.activate(window);
    close(id, CloseReason::Dismissed);
    return asks || window != XCB_WINDOW_NONE;
  }
  const auto it = std::ranges::find_if(missed_, is_it);
  if (it == missed_.end()) return true;  // gone meanwhile: nothing is to be started for it
  const xcb_window_t window = windows_.find(*it);
  missed_.erase(it);
  missed_changed();
  if (window == XCB_WINDOW_NONE) return false;
  windows_.activate(window);
  return true;
}

void Center::forget(std::uint32_t id) {
  if (std::erase_if(missed_, [id](const Notification &n) { return n.id == id; }) > 0) return missed_changed();
  if (std::ranges::any_of(waiting_, [id](const Notification &n) { return n.id == id; }))
    close(id, CloseReason::Dismissed);
}

void Center::forget_all() {
  missed_.clear();
  while (!waiting_.empty()) {
    const std::uint32_t id = waiting_.front().id;
    waiting_.pop_front();
    if (bus_) bus_->send_closed(id, CloseReason::Dismissed);
  }
  missed_changed();
}

void Center::start_timer(Popup &popup) {
  Ntk::remove_timeout(on_timer, &popup);
  const Notification &n = popup.notification();
  if (n.timeout_ms == 0 || (n.timeout_ms < 0 && n.urgency == Urgency::Critical)) return;
  const int ms = n.timeout_ms < 0 ? kDefaultMs : std::clamp(n.timeout_ms, kMinMs, kMaxMs);
  Ntk::add_timeout(ms / 1000.0, on_timer, &popup);
}

void Center::on_timer(void *data) {
  auto *popup = static_cast<Popup *>(data);
  static_cast<Center *>(popup->user_data())->close(popup->notification().id,
                                                   CloseReason::Expired);
}

}  // namespace nde
