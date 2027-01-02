// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How much is used at the moment, from two snapshots, and which processes
// belong to one program.
#pragma once

#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sampler.hpp"

namespace nexo {

struct Usage {
  double processor = 0;      // 0 to 1, of all processors together
  std::uint64_t memory = 0;  // bytes
  double disk = 0;           // bytes a second
  double graphics = 0;       // 0 to 1

  Usage &operator+=(const Usage &other);
};

struct Running {
  Process process;
  Usage usage;
};

struct DriveUse {
  Drive drive;
  double busy = 0, read = 0, written = 0;  // 0 to 1; bytes a second
};
struct LinkUse {
  std::string id;
  double received = 0, sent = 0;
};

struct Now {
  std::vector<Running> processes;
  double processor = 0;            // 0 to 1
  std::vector<double> processors;  // each alone
  double disk = 0;                 // of the busiest drive
  double graphics = 0;             // of the busiest card
  std::vector<DriveUse> drives;
  std::vector<LinkUse> links;
  Snapshot snapshot;  // without the processes
};
// Without an earlier one nothing is known to have been used.
Now compare(const Snapshot *before, Snapshot after);

enum class Kind { App, Background, System };

// What the windows of a process say about it.
struct Shown {
  std::string name, icon;
  bool hangs = false;
};

struct Group {
  Kind kind = Kind::Background;
  std::string name, icon;
  bool hangs = false;
  std::vector<const Running *> members;  // the first is the one it is about
  Usage usage;
};
// A process belongs to the program that started it: to the nearest one with a window, or to one of
// the same name. `me` is the user whose processes aren't the system's.
std::vector<Group> group(const std::vector<Running> &processes, const std::map<pid_t, Shown> &windows, uid_t me);

// "1:02:03", or with days before it
std::string duration_text(double seconds);

}  // namespace nexo
