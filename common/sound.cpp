// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "sound.hpp"

#include <NTK/Ntk.H>
#include <pulse/pulseaudio.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nde {

// Of the desktop's own sounds, which aren't in the list of programs that play.
static constexpr const char *kEventRole = "event";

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
  std::map<std::uint32_t, pa_cvolume> program_volumes;
  bool asking = false, ask_again = false;
  bool with_cues = false;
  // With the mutex:
  std::mutex mutex;
  State state;

  bool start();
  void connect();
  void stop();
  void publish(const State &now);
  void ask();
  void teach(Cue cue);
  // The questions follow each other; the answers of two rounds would mix.
  bool go_on(pa_operation *operation);
  void finish();

  static Link *of(void *self) { return static_cast<Link *>(self); }
  static void done(pa_operation *operation) {
    if (operation) pa_operation_unref(operation);
  }
  static void on_state(pa_context *context, void *self);
  static void on_cue(pa_stream *stream, void *samples);
  static void on_event(pa_context *, pa_subscription_event_type_t, std::uint32_t, void *self) {
    of(self)->ask();
  }
  static void on_server(pa_context *context, const pa_server_info *info, void *self);
  static void on_sink(pa_context *, const pa_sink_info *info, int last, void *self);
  static void on_source(pa_context *context, const pa_source_info *info, int last, void *self);
  static void on_listener(pa_context *, const pa_source_output_info *info, int last, void *self);
  static void on_program(pa_context *, const pa_sink_input_info *info, int last, void *self);
  static void on_card(pa_context *, const pa_card_info *info, int last, void *self);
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
  context = pa_context_new(pa_threaded_mainloop_get_api(loop), "Nexo Desktop");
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

void Sound::Link::ask() {
  if (std::exchange(asking, true)) {
    ask_again = true;
    return;
  }
  go_on(pa_context_get_server_info(context, on_server, this));
}

bool Sound::Link::go_on(pa_operation *operation) {
  if (!operation) asking = false;  // the connection has just ended
  done(operation);
  return operation != nullptr;
}

void Sound::Link::finish() {
  asking = false;
  publish(gathered);
  if (std::exchange(ask_again, false)) ask();
}

void Sound::Link::on_state(pa_context *context, void *self) {
  const pa_context_state_t now = pa_context_get_state(context);
  if (now == PA_CONTEXT_READY) {
    constexpr auto kWhat = static_cast<pa_subscription_mask_t>(
        PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SOURCE |
        PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT | PA_SUBSCRIPTION_MASK_SINK_INPUT | PA_SUBSCRIPTION_MASK_CARD);
    done(pa_context_subscribe(context, kWhat, nullptr, nullptr));
    if (of(self)->with_cues)
      for (const Cue cue : kCues) of(self)->teach(cue);
    of(self)->ask();
  } else if (!PA_CONTEXT_IS_GOOD(now)) {
    of(self)->asking = of(self)->ask_again = false;
    of(self)->publish({});
    // The server ended or was replaced. Not at once: it may need a moment.
    constexpr pa_usec_t kRetry = 2 * PA_USEC_PER_SEC;
    pa_context_rttime_new(context, pa_rtclock_now() + kRetry, on_retry, self);
  }
}

// The server keeps the sound and plays it when it is told to: a click comes at once.
void Sound::Link::teach(Cue cue) {
  constexpr pa_sample_spec kSpec{PA_SAMPLE_S16NE, kCueRate, 1};
  const std::unique_ptr<pa_proplist, decltype(&pa_proplist_free)> properties(pa_proplist_new(), pa_proplist_free);
  if (!properties) return;
  pa_proplist_sets(properties.get(), PA_PROP_MEDIA_ROLE, kEventRole);
  pa_stream *const stream = pa_stream_new_with_proplist(context, cue_name(cue), &kSpec, nullptr, properties.get());
  if (!stream) return;
  auto *samples = new std::vector<std::int16_t>(cue_samples(cue));  // until on_cue() sees the end
  pa_stream_set_state_callback(stream, on_cue, samples);
  if (pa_stream_connect_upload(stream, samples->size() * sizeof(std::int16_t)) < 0) {
    pa_stream_set_state_callback(stream, nullptr, nullptr);
    pa_stream_unref(stream);
    delete samples;
  }
}

void Sound::Link::on_cue(pa_stream *stream, void *data) {
  auto *samples = static_cast<std::vector<std::int16_t> *>(data);
  const pa_stream_state_t now = pa_stream_get_state(stream);
  if (now == PA_STREAM_READY) {
    if (pa_stream_write(stream, samples->data(), samples->size() * sizeof(std::int16_t), nullptr, 0, PA_SEEK_RELATIVE) == 0)
      pa_stream_finish_upload(stream);
    else pa_stream_disconnect(stream);
  } else if (now == PA_STREAM_FAILED || now == PA_STREAM_TERMINATED) {
    pa_stream_set_state_callback(stream, nullptr, nullptr);
    pa_stream_unref(stream);
    delete samples;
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

namespace {

std::string text_or(const char *text, const char *otherwise) { return text ? text : otherwise ? otherwise : ""; }

}  // namespace

void Sound::Link::on_server(pa_context *context, const pa_server_info *info, void *self) {
  Link *const link = of(self);
  link->gathered = {};
  link->listening_in.clear();
  link->users.clear();
  link->program_volumes.clear();
  if (!info) return link->finish();
  link->sink = text_or(info->default_sink_name, nullptr);
  link->source = text_or(info->default_source_name, nullptr);
  link->go_on(pa_context_get_sink_info_list(context, on_sink, self));
}

void Sound::Link::on_sink(pa_context *context, const pa_sink_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    link->go_on(pa_context_get_source_info_list(context, on_source, self));
    return;
  }
  const std::string id = text_or(info->name, nullptr);
  const bool in_use = id == link->sink;
  link->gathered.outputs.push_back({id, text_or(info->description, info->name), in_use});
  if (!in_use) return;
  link->gathered.available = true;
  link->volume = info->volume;
  link->gathered.muted = info->mute != 0;
  link->gathered.percent = percent_of(info->volume);
  for (std::uint32_t i = 0; info->ports && i < info->n_ports; ++i) {
    const pa_sink_port_info *port = info->ports[i];
    if (port->available == PA_PORT_AVAILABLE_NO && port != info->active_port) continue;
    if (port == info->active_port) link->gathered.port = static_cast<int>(link->gathered.ports.size());
    link->gathered.ports.push_back({text_or(port->name, nullptr), text_or(port->description, port->name)});
  }
}

void Sound::Link::on_source(pa_context *context, const pa_source_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    link->go_on(pa_context_get_source_output_info_list(context, on_listener, self));
    return;
  }
  if (info->monitor_of_sink != PA_INVALID_INDEX) {
    link->listening_in.insert(info->index);
    return;
  }
  const std::string id = text_or(info->name, nullptr);
  const bool in_use = id == link->source;
  link->gathered.inputs.push_back({id, text_or(info->description, info->name), in_use});
  if (!in_use) return;
  link->source_volume = info->volume;
  link->gathered.microphone.available = true;
  link->gathered.microphone.muted = info->mute != 0;
  link->gathered.microphone.percent = percent_of(info->volume);
}

void Sound::Link::on_listener(pa_context *context, const pa_source_output_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    std::ranges::sort(link->users);
    const auto twice = std::ranges::unique(link->users);
    link->users.erase(twice.begin(), twice.end());
    link->gathered.microphone.users = link->users;
    link->go_on(pa_context_get_sink_input_info_list(context, on_program, self));
    return;
  }
  if (info->corked || link->listening_in.contains(info->source) || only_measures(*info)) return;
  const char *name = pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_NAME);
  if (!name) name = info->name;
  link->users.emplace_back(name ? name : "?");
}

void Sound::Link::on_card(pa_context *, const pa_card_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) return link->finish();
  constexpr std::size_t kMost = 30;
  if (link->gathered.cards.size() >= kMost || !info->profiles2) return;
  Card card{text_or(info->name, nullptr),
            text_or(pa_proplist_gets(info->proplist, PA_PROP_DEVICE_DESCRIPTION), info->name), {}, -1};
  for (std::uint32_t i = 0; i < info->n_profiles; ++i) {
    const pa_card_profile_info2 *profile = info->profiles2[i];
    if (!profile) break;
    const bool current = profile == info->active_profile2;
    if (profile->available == 0 && !current) continue;  // nothing is plugged in there
    if (current) card.current = static_cast<int>(card.profiles.size());
    card.profiles.push_back({text_or(profile->name, nullptr), text_or(profile->description, profile->name)});
  }
  link->gathered.cards.push_back(std::move(card));
}

void Sound::Link::on_program(pa_context *context, const pa_sink_input_info *info, int last, void *self) {
  Link *const link = of(self);
  if (last != 0 || !info) {
    link->go_on(pa_context_get_card_info_list(context, on_card, self));
    return;
  }
  if (!info->has_volume || !info->volume_writable) return;
  const char *role = pa_proplist_gets(info->proplist, PA_PROP_MEDIA_ROLE);
  if (role && std::string_view(role) == kEventRole) return;
  constexpr std::size_t kMost = 30;
  if (link->gathered.programs.size() >= kMost) return;
  const char *name = pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_NAME);
  link->program_volumes[info->index] = info->volume;
  link->gathered.programs.push_back(
      {.id = info->index,
       .name = text_or(name, info->name),
       .icon = text_or(pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_ICON_NAME),
                       pa_proplist_gets(info->proplist, PA_PROP_APPLICATION_PROCESS_BINARY)),
       .title = name ? text_or(info->name, nullptr) : std::string(),
       .percent = percent_of(info->volume),
       .muted = info->mute != 0});
}

Sound::Sound(std::function<void()> changed, bool with_cues) : link_(std::make_shared<Link>()) {
  link_->with_cues = with_cues;
  link_->changed = std::move(changed);
  if (!link_->start()) link_->stop();
}

Sound::~Sound() { link_->stop(); }

Sound::State Sound::state() const {
  const std::lock_guard lock(link_->mutex);
  return link_->state;
}

void Sound::play(Cue cue) {
  if (!link_->loop || !state().available) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_play_sample(link_->context, cue_name(cue), nullptr, PA_VOLUME_INVALID, nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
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

void Sound::use_output(const std::string &id) {
  if (!link_->loop) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_default_sink(link_->context, id.c_str(), nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::use_input(const std::string &id) {
  if (!link_->loop) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_default_source(link_->context, id.c_str(), nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::use_port(const std::string &id) {
  if (!link_->loop) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_sink_port_by_name(link_->context, link_->sink.c_str(), id.c_str(), nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::use_profile(const std::string &card, const std::string &profile) {
  if (!link_->loop) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_card_profile_by_name(link_->context, card.c_str(), profile.c_str(), nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::set_program_percent(std::uint32_t id, int percent) {
  if (!link_->loop) return;
  constexpr int kMost = 100;
  const auto level = static_cast<pa_volume_t>(std::lround(std::clamp(percent, 0, kMost) / 100.0 * PA_VOLUME_NORM));
  pa_threaded_mainloop_lock(link_->loop);
  if (const auto it = link_->program_volumes.find(id); it != link_->program_volumes.end()) {
    pa_cvolume volume = it->second;
    if (pa_cvolume_valid(&volume)) {
      pa_cvolume_scale(&volume, level);
      Link::done(pa_context_set_sink_input_volume(link_->context, id, &volume, nullptr, nullptr));
    }
  }
  pa_threaded_mainloop_unlock(link_->loop);
}

void Sound::set_program_muted(std::uint32_t id, bool muted) {
  if (!link_->loop) return;
  pa_threaded_mainloop_lock(link_->loop);
  Link::done(pa_context_set_sink_input_mute(link_->context, id, muted, nullptr, nullptr));
  pa_threaded_mainloop_unlock(link_->loop);
}

}  // namespace nde
