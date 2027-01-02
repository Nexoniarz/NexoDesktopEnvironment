// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "usage.hpp"

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdio>
#include <utility>

namespace nexo {

namespace {

// Sums can begin anew, as when a device was away.
double grown(std::uint64_t before, std::uint64_t after) { return after > before ? static_cast<double>(after - before) : 0; }
double share(double part, double all) { return all > 0 ? std::clamp(part / all, 0.0, 1.0) : 0; }

double busy_share(const Work &before, const Work &after) { return share(grown(before.busy, after.busy), grown(before.all, after.all)); }

template <typename Thing>
const Thing *same(const std::vector<Thing> &things, const std::string &id) {
  const auto it = std::ranges::find(things, id, &Thing::id);
  return it == things.end() ? nullptr : &*it;
}

}  // namespace

Usage &Usage::operator+=(const Usage &other) {
  processor += other.processor;
  memory += other.memory;
  disk += other.disk;
  graphics = std::min(graphics + other.graphics, 1.0);
  return *this;
}

Now compare(const Snapshot *before, Snapshot after) {
  Now out;
  constexpr double kShortest = 0.001;
  const double seconds = before ? std::max(std::chrono::duration<double>(after.when - before->when).count(), kShortest) : 0;
  const double processors = static_cast<double>(std::max<std::size_t>(after.processors.size(), 2) - 1);
  std::map<pid_t, const Process *> earlier;
  if (before)
    for (const Process &p : before->processes) earlier[p.pid] = &p;
  for (Process &p : after.processes) {
    Usage usage;
    usage.memory = p.memory;
    usage.graphics = p.graphics;
    const auto it = earlier.find(p.pid);
    if (it != earlier.end() && it->second->started == p.started) {
      const Process &was = *it->second;
      usage.processor = share(p.seconds - was.seconds, seconds * processors);
      usage.disk = grown(was.disk, p.disk) / seconds;
      usage.graphics = std::min(usage.graphics + share(p.graphics_seconds - was.graphics_seconds, seconds), 1.0);
    }
    out.processes.push_back({p, usage});
  }
  if (before && before->processors.size() == after.processors.size() && !after.processors.empty()) {
    out.processor = busy_share(before->processors[0], after.processors[0]);
    for (std::size_t i = 1; i < after.processors.size(); ++i)
      out.processors.push_back(busy_share(before->processors[i], after.processors[i]));
  } else if (after.processors.empty()) {
    for (const Running &r : out.processes) out.processor = std::min(out.processor + r.usage.processor, 1.0);
  }
  for (const Drive &drive : after.drives) {
    DriveUse use{.drive = drive};
    if (const Drive *was = before ? same(before->drives, drive.id) : nullptr) {
      use.busy = share(drive.busy - was->busy, seconds);
      use.read = grown(was->read, drive.read) / seconds;
      use.written = grown(was->written, drive.written) / seconds;
    }
    out.disk = std::max(out.disk, use.busy);
    out.drives.push_back(std::move(use));
  }
  for (const Link &link : after.links) {
    LinkUse use{.id = link.id};
    if (const Link *was = before ? same(before->links, link.id) : nullptr) {
      use.received = grown(was->received, link.received) / seconds;
      use.sent = grown(was->sent, link.sent) / seconds;
    }
    out.links.push_back(std::move(use));
  }
  for (const Card &card : after.cards) out.graphics = std::max(out.graphics, card.busy);
  out.snapshot = std::move(after);
  out.snapshot.processes.clear();
  return out;
}

std::vector<Group> group(const std::vector<Running> &processes, const std::map<pid_t, Shown> &windows, uid_t me) {
  std::map<pid_t, const Running *> by_pid;
  for (const Running &r : processes) by_pid[r.process.pid] = &r;
  // The process whose group it is in. A chain of parents can't be longer than all of them.
  const auto head_of = [&](const Running &r) {
    const Running *background = &r;
    const Running *at = &r;
    for (std::size_t steps = 0; steps <= processes.size(); ++steps) {
      if (windows.contains(at->process.pid)) return at;
      const auto parent = by_pid.find(at->process.parent);
      if (parent == by_pid.end() || parent->second->process.user != r.process.user) break;
      at = parent->second;
      if (at->process.name == background->process.name) background = at;
    }
    return background;
  };
  std::map<const Running *, Group> groups;
  for (const Running &r : processes) groups[head_of(r)].members.push_back(&r);
  std::vector<Group> out;
  for (auto &[head, g] : groups) {
    const auto window = windows.find(head->process.pid);
    g.kind = window != windows.end() ? Kind::App : head->process.user == me ? Kind::Background : Kind::System;
    g.name = head->process.name;
    if (window != windows.end()) {
      if (!window->second.name.empty()) g.name = window->second.name;
      g.icon = window->second.icon;
      g.hangs = window->second.hangs;
    }
    std::ranges::stable_partition(g.members, [h = head](const Running *r) { return r == h; });
    for (const Running *r : g.members) g.usage += r->usage;
    out.push_back(std::move(g));
  }
  return out;
}

std::string duration_text(double seconds) {
  constexpr std::uint64_t kMinute = 60, kHour = 3600, kDay = 86400;
  const auto all = static_cast<std::uint64_t>(std::max(seconds, 0.0));
  std::array<char, 64> text{};
  if (all >= kDay)
    std::snprintf(text.data(), text.size(), "%" PRIu64 ":%02" PRIu64 ":%02" PRIu64 ":%02" PRIu64, all / kDay, all % kDay / kHour,
                  all % kHour / kMinute, all % kMinute);
  else
    std::snprintf(text.data(), text.size(), "%" PRIu64 ":%02" PRIu64 ":%02" PRIu64, all / kHour, all % kHour / kMinute, all % kMinute);
  return text.data();
}

}  // namespace nexo
