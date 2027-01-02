// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the system says about its processes and parts at one moment: mostly
// sums since the start, so two of them tell how much was used in between.
#pragma once

#include <sys/types.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nexo {

struct Process {
  pid_t pid = 0, parent = 0;
  std::uint64_t started = 0;  // tells it from another one that gets the number later
  uid_t user = 0;
  std::string owner;    // the user's name
  std::string name, command;
  char state = '?';     // as ps(1) has them; T is stopped
  int nice = 0, threads = 1;
  double seconds = 0;        // of a processor it has used
  std::uint64_t memory = 0;  // bytes, without what it shares with others
  std::uint64_t disk = 0;    // bytes read and written; only of the user's own
  double graphics_seconds = 0;  // of a graphics card it has used
  double graphics = 0;          // 0 to 1; where the driver tells the share itself
};

struct Work {
  std::uint64_t busy = 0, all = 0;
};
struct Drive {
  std::string id, name;
  std::uint64_t size = 0, read = 0, written = 0;  // bytes
  double busy = 0;                                // seconds
};
struct Link {
  std::string id;
  std::uint64_t received = 0, sent = 0;  // bytes
};
struct Card {
  std::string id, name;
  double busy = 0;                  // 0 to 1
  std::uint64_t used = 0, all = 0;  // bytes of its memory
  std::optional<double> degrees, watts;
};

struct Snapshot {
  std::chrono::steady_clock::time_point when;
  std::vector<Process> processes;
  std::vector<Work> processors;  // the first is all of them
  double megahertz = 0;
  std::optional<double> degrees;  // of the processor
  std::uint64_t memory = 0, available = 0, cached = 0, swap = 0, swap_free = 0;
  double up = 0;  // seconds since the start
  std::vector<Drive> drives;
  std::vector<Link> links;
  std::vector<Card> cards;
};

class Nvidia;

// Not for two threads at once.
class Sampler {
 public:
  // The folders are others in tests.
  explicit Sampler(std::filesystem::path proc = "/proc", std::filesystem::path sys = "/sys");
  ~Sampler();
  Sampler(const Sampler &) = delete;
  Sampler &operator=(const Sampler &) = delete;

  Snapshot take();

 private:
  void processes(Snapshot &out);
  void system(Snapshot &out) const;
  void drives(Snapshot &out) const;
  void links(Snapshot &out) const;
  void cards(Snapshot &out);
  std::optional<double> processor_degrees() const;
  double graphics_seconds(pid_t pid) const;
  const std::string &owner(uid_t user);

  std::filesystem::path proc_, sys_;
  std::map<uid_t, std::string> owners_;
  std::unique_ptr<Nvidia> nvidia_;
};

// A line of /proc/PID/stat; false if it is none. The name in it may have spaces and brackets.
struct Stat {
  std::string name;
  char state = '?';
  pid_t parent = 0;
  std::uint64_t flags = 0, ticks = 0, started = 0;
  int nice = 0, threads = 0;
};
std::optional<Stat> parse_stat(std::string_view line);
// Of what `ps` prints on systems without /proc: see kPsColumns.
extern const std::vector<std::string> kPsColumns;
std::vector<Process> parse_ps(const std::string &text);
// "1-02:03:04.5" in seconds
double parse_ps_time(std::string_view time);

// Whether this is still the same process.
bool is_there(pid_t pid, std::uint64_t started);

}  // namespace nexo
