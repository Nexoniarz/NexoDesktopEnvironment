// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "sound.hpp"

#include <NTK/Ntk.H>
#include <pulse/pulseaudio.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace nde {

// libpulse runs in a thread of its own, as its event loop isn't ours.
struct Sound::Link : std::enable_shared_from_this<Link> {
  std::function<void()> changed;  // only in the main thread
  pa_threaded_mainloop *loop = nullptr;
  pa_context *context = nullptr;
  // Only with the loop's lock:
  std::string sink, source;
  pa_cvolume volume{}, source_volume{};
  State gathered;                      // from the answers so far
  std::set<std::uint32_t> listening_in;  // sources that are what an output plays
  std::vector<std::string> users;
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
  static void on_source(pa_context *context, const pa_source_info *info, int last, void *self);
  static void on_listener(pa_context *, const pa_source_output_info *info, int last, void *self);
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
    constexpr auto kWhat = static_cast<pa_subscription_mask_t>(
        PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SOURCE |
        PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT);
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

namespace {

int percent_of(const pa_cvolume &volume) {
  // The loudest channel, so that scaling all by the same factor keeps the balance.
  return static_cast<int>(std::lround(static_cast<double>(pa_cvolume_max(&volume)) / PA_VOLUME_NORM * 100));
}

// Settings programs show how loud it is, which nobody would call listening.
bool only_measures(const pa_source_output_info &info) {
  const char *id = pa_proplist_gets(info.proplist, PA_PROP_APPLICATION_ID);
  return (info.resample_method && std::string_view(info.resample_method) == "peaks") ||
         (id && std::string_view(id) == "org.PulseAudio.pavucontrol");
}

}  // namespace

void Sound::Link::on_server(pa_context *context, const pa_server_info *info, void *self) {
  Link *const link = of(self);
  if (!info) return link->publish({});
  link->sink = info->default_sink_name ? info->default_sink_name : "";
  link->source = info->default_source_name ? info->default_source_name : "";
  if (link->sink.empty()) {
    link->gathered.available = false;
    link->publish(link->gathered);
  } else {
    done(pa_context_get_sink_info_by_name(context, link->sink.c_str(), on_sink, self));
  }
  link->listening_in.clear();
  link->gathered.microphone = {};
  done(pa_context_get_source_info_list(context, on_source, self));
}

void Sound::Link::on_sink(pa_context *, const pa_sink_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last > 0) return;
  link->gathered.available = info != nullptr;
  if (info) {
    link->volume = info->volume;
    link->gathered.muted = info->mute != 0;
    link->gathered.percent = percent_of(info->volume);
  }
  link->publish(link->gathered);
}

void Sound::Link::on_source(pa_context *context, const pa_source_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    link->users.clear();
    done(pa_context_get_source_output_info_list(context, on_listener, self));
    return;
  }
  if (info->monitor_of_sink != PA_INVALID_INDEX) {
    link->listening_in.insert(info->index);
  } else if (info->name && link->source == info->name) {
    link->source_volume = info->volume;
    link->gathered.microphone.available = true;
    link->gathered.microphone.muted = info->mute != 0;
    link->gathered.microphone.percent = percent_of(info->volume);
  }
}

void Sound::Link::on_listener(pa_context *, const pa_source_output_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    std::ranges::sort(link->users);
    const auto twice = std::ranges::unique(link->users);
    link->users.erase(twice.begin(), twice.end());
    link->gathered.microphone.users = link->users;
    link->publish(link->gathered);
    return;
  }
  if (info->corked || link->listening_in.contains(info->source) || only_measures(*info)) return;
  const char *name = pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_NAME);
  if (!name) name = info->name;
  link->users.emplace_back(name ? name : "?");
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

void Sound::set_microphone_percent(int percent) {
  if (!link_->loop || !state().microphone.available) return;
  constexpr int kMost = 100;
  const auto level = static_cast<pa_volume_t>(std::lround(std::clamp(percent, 0, kMost) / 100.0 * PA_VOLUME_NORM));
  pa_threaded_mainloop_lock(link_->loop);
  pa_cvolume volume = link_->source_volume;
  if (pa_cvolume_valid(&volume)) {
    pa_cvolume_scale(&volume, level);
    Link::done(pa_context_set_source_volume_by_name(link_->context, link_->source.c_str(), &volume, nullptr, nullptr));
    Link::done(pa_context_set_source_mute_by_name(link_->context, link_->source.c_str(), 0, nullptr, nullptr));
  }
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::set_microphone_muted(bool muted) {
  if (!link_->loop || !state().microphone.available) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_source_mute_by_name(link_->context, link_->source.c_str(), muted, nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

}  // namespace nde
