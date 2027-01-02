// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "nvidia.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <array>

namespace nexo {

namespace {

constexpr double kPercent = 100, kMilli = 1000;

// A driver isn't made to be taken out of a program again.
#ifdef RTLD_NODELETE
constexpr int kStays = RTLD_NODELETE;
#else
constexpr int kStays = 0;
#endif

// As NVIDIA's documentation of NVML describes them.
struct Device;
struct Busy {
  unsigned graphics, memory;
};
struct Memory {
  unsigned long long all, free, used;
};
struct Share {
  unsigned pid;
  unsigned long long when;
  unsigned graphics, memory, encoder, decoder;
};

}  // namespace

struct Nvidia::Library {
  struct Close {
    void operator()(void *handle) const noexcept { dlclose(handle); }
  };
  std::unique_ptr<void, Close> handle;
  int (*init)() = nullptr;
  int (*shutdown)() = nullptr;
  int (*by_address)(const char *, Device **) = nullptr;
  int (*name)(Device *, char *, unsigned) = nullptr;
  int (*busy)(Device *, Busy *) = nullptr;
  int (*memory)(Device *, Memory *) = nullptr;
  int (*degrees)(Device *, int, unsigned *) = nullptr;
  int (*milliwatts)(Device *, unsigned *) = nullptr;
  int (*shares)(Device *, Share *, unsigned *, unsigned long long) = nullptr;
  bool ready = false;

  template <typename Function>
  bool find(Function &function, const char *symbol) {
    function = reinterpret_cast<Function>(dlsym(handle.get(), symbol));  // POSIX says that this works
    return function != nullptr;
  }
};

Nvidia::Nvidia() : library_(std::make_unique<Library>()) {
  Library &l = *library_;
  // The second is where NixOS has the drivers, which it doesn't tell the loader.
  for (const char *file : {"libnvidia-ml.so.1", "/run/opengl-driver/lib/libnvidia-ml.so.1"})
    if (!l.handle) l.handle.reset(dlopen(file, RTLD_NOW | RTLD_LOCAL | kStays));
  if (!l.handle) return;
  l.ready = l.find(l.init, "nvmlInit_v2") && l.find(l.shutdown, "nvmlShutdown") &&
            l.find(l.by_address, "nvmlDeviceGetHandleByPciBusId_v2") && l.find(l.name, "nvmlDeviceGetName") &&
            l.find(l.busy, "nvmlDeviceGetUtilizationRates") && l.find(l.memory, "nvmlDeviceGetMemoryInfo") && l.init() == 0;
  l.find(l.degrees, "nvmlDeviceGetTemperature");
  l.find(l.milliwatts, "nvmlDeviceGetPowerUsage");
  l.find(l.shares, "nvmlDeviceGetProcessUtilization");
}

Nvidia::~Nvidia() {
  if (library_->ready) library_->shutdown();
}

bool Nvidia::read(Card &card, std::vector<Process> &processes) {
  const Library &l = *library_;
  Device *device = nullptr;
  if (!l.ready || l.by_address(card.id.c_str(), &device) != 0) return false;
  std::array<char, 96> name{};
  Busy busy{};
  Memory memory{};
  if (l.name(device, name.data(), name.size() - 1) == 0) card.name = name.data();
  if (l.busy(device, &busy) == 0) card.busy = std::min(busy.graphics / kPercent, 1.0);
  if (l.memory(device, &memory) == 0) {
    card.used = memory.used;
    card.all = memory.all;
  }
  unsigned value = 0;
  if (l.degrees && l.degrees(device, 0, &value) == 0) card.degrees = value;
  if (l.milliwatts && l.milliwatts(device, &value) == 0) card.watts = value / kMilli;
  if (!l.shares) return true;
  constexpr unsigned kMost = 1024;
  std::vector<Share> shares(kMost);
  unsigned count = kMost;
  unsigned long long &last = last_[card.id];
  if (l.shares(device, shares.data(), &count, last) != 0) return true;  // nothing used it
  shares.resize(std::min(count, kMost));
  std::map<unsigned, Share> newest;
  for (const Share &share : shares) {
    last = std::max(last, share.when);
    if (const auto [it, is_new] = newest.try_emplace(share.pid, share); !is_new && it->second.when < share.when) it->second = share;
  }
  for (Process &p : processes)
    if (const auto it = newest.find(static_cast<unsigned>(p.pid)); it != newest.end())
      p.graphics = std::min(p.graphics + std::min(it->second.graphics, 100U) / kPercent, 1.0);
  return true;
}

}  // namespace nexo
