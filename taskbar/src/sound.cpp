// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "sound.hpp"

#include <NTK/Ntk.H>
#include <pulse/pulseaudio.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <utility>

namespace nde {

// libpulse runs in a thread of its own, as its event loop isn't ours.
struct Sound::Link : std::enable_shared_from_this<Link> {
  std::function<void()> changed;  // only in the main thread
  pa_threaded_mainloop *loop = nullptr;
  pa_context *context = nullptr;
  // Only with the loop's lock:
  std::string sink;
  pa_cvolume volume{};
  // With the mutex:
  std::mutex mutex;
  State state;

  bool start();
  void connect();
  void stop();
  void publish(const State &now);
  void ask();

  static Link *of(void *self) { return static_cast<Link *>(self); }
  static void done(pa_operation *operation) {
    if (operation) pa_operation_unref(operation);
  }
  static void on_state(pa_context *context, void *self);
  static void on_event(pa_context *, pa_subscription_event_type_t, std::uint32_t, void *self) {
    of(self)->ask();
  }
  static void on_server(pa_context *context, const pa_server_info *info, void *self);
  static void on_sink(pa_context *, const pa_sink_info *info, int last, void *self);
  static void on_retry(pa_mainloop_api *api, pa_time_event *event, const timeval *, void *self);
};

bool Sound::Link::start() {
  loop = pa_threaded_mainloop_new();
  if (!loop) return false;
  connect();
  return pa_threaded_mainloop_start(loop) == 0;
}

void Sound::Link::connect() {
  if (context) {
    pa_context_set_state_callback(context, nullptr, nullptr);
    pa_context_set_subscribe_callback(context, nullptr, nullptr);
    pa_context_disconnect(context);
    pa_context_unref(context);
  }
  context = pa_context_new(pa_threaded_mainloop_get_api(loop), "nexo-taskbar");
  if (!context) return;
  pa_context_set_state_callback(context, on_state, this);
  pa_context_set_subscribe_callback(context, on_event, this);
  // It waits for a server that isn't there yet, and doesn't start one itself.
  constexpr auto kFlags = static_cast<pa_context_flags_t>(PA_CONTEXT_NOAUTOSPAWN | PA_CONTEXT_NOFAIL);
  pa_context_connect(context, nullptr, kFlags, nullptr);
}

void Sound::Link::stop() {
  if (!loop) return;
  pa_threaded_mainloop_stop(loop);
  if (context) {
    pa_context_set_state_callback(context, nullptr, nullptr);
    pa_context_disconnect(context);
    pa_context_unref(context);
  }
  pa_threaded_mainloop_free(loop);
  loop = nullptr;
}

void Sound::Link::publish(const State &now) {
  {
    const std::lock_guard lock(mutex);
    if (state == now) return;
    state = now;
  }
  // The taskbar may be gone when the main thread gets to it.
  auto *again = new std::weak_ptr<Link>(weak_from_this());
  const auto tell = [](void *data) {
    const std::unique_ptr<std::weak_ptr<Link>> link(static_cast<std::weak_ptr<Link> *>(data));
    if (const auto self = link->lock()) self->changed();
  };
  if (Ntk::awake(tell, again) != 0) delete again;
}

void Sound::Link::ask() { done(pa_context_get_server_info(context, on_server, this)); }

void Sound::Link::on_state(pa_context *context, void *self) {
  const pa_context_state_t now = pa_context_get_state(context);
  if (now == PA_CONTEXT_READY) {
    constexpr auto kWhat = static_cast<pa_subscription_mask_t>(PA_SUBSCRIPTION_MASK_SINK |
                                                               PA_SUBSCRIPTION_MASK_SERVER);
    done(pa_context_subscribe(context, kWhat, nullptr, nullptr));
    of(self)->ask();
  } else if (!PA_CONTEXT_IS_GOOD(now)) {
    of(self)->publish({});
    // The server ended or was replaced. Not at once: it may need a moment.
    constexpr pa_usec_t kRetry = 2 * PA_USEC_PER_SEC;
    pa_context_rttime_new(context, pa_rtclock_now() + kRetry, on_retry, self);
  }
}

void Sound::Link::on_retry(pa_mainloop_api *api, pa_time_event *event, const timeval *, void *self) {
  api->time_free(event);
  of(self)->connect();
}

void Sound::Link::on_server(pa_context *context, const pa_server_info *info, void *self) {
  if (!info || !info->default_sink_name) return of(self)->publish({});
  of(self)->sink = info->default_sink_name;
  done(pa_context_get_sink_info_by_name(context, info->default_sink_name, on_sink, self));
}

void Sound::Link::on_sink(pa_context *, const pa_sink_info *info, int last, void *self) {
  if (last > 0 || !info) {
    if (last < 0) of(self)->publish({});
    return;
  }
  of(self)->volume = info->volume;
  // The loudest channel, so that scaling all by the same factor keeps the balance.
  const double part = static_cast<double>(pa_cvolume_max(&info->volume)) / PA_VOLUME_NORM;
  of(self)->publish({true, info->mute != 0, static_cast<int>(std::lround(part * 100))});
}

Sound::Sound(std::function<void()> changed) : link_(std::make_shared<Link>()) {
  link_->changed = std::move(changed);
  if (!link_->start()) link_->stop();
}

Sound::~Sound() { link_->stop(); }

Sound::State Sound::state() const {
  const std::lock_guard lock(link_->mutex);
  return link_->state;
}

void Sound::set_percent(int percent) {
  if (!link_->loop || !state().available) return;
  constexpr int kMost = 100;  // louder than that distorts
  const auto level = static_cast<pa_volume_t>(
      std::lround(std::clamp(percent, 0, kMost) / 100.0 * PA_VOLUME_NORM));
  pa_threaded_mainloop_lock(link_->loop);
  pa_cvolume volume = link_->volume;
  if (pa_cvolume_valid(&volume)) {
    pa_cvolume_scale(&volume, level);
    Link::done(pa_context_set_sink_volume_by_name(link_->context, link_->sink.c_str(), &volume,
                                                  nullptr, nullptr));
    Link::done(pa_context_set_sink_mute_by_name(link_->context, link_->sink.c_str(), 0, nullptr,
                                                nullptr));
  }
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::set_muted(bool muted) {
  if (!link_->loop || !state().available) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_sink_mute_by_name(link_->context, link_->sink.c_str(), muted, nullptr,
                                              nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

}  // namespace nde
