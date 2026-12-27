// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Copying, moving, throwing away: the long work with files, for a thread of its
// own. Nothing is ever overwritten; what is to be replaced goes to the trash.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace nexo {

enum class Clash { Skip, KeepBoth, Replace };  // when there is something with that name

struct Work {
  enum class Kind { Copy, Move, Trash, Restore, Delete };
  Kind kind = Kind::Copy;
  std::vector<std::filesystem::path> files;
  std::filesystem::path folder;  // for Copy and Move: into this one
  Clash clash = Clash::Skip;
  std::filesystem::path data_home;  // where the trash is
};

class Progress {
 public:
  std::atomic<std::uint64_t> done{0}, all{0};  // bytes; all is 0 while it isn't known
  std::atomic<bool> stop{false};

  void now(const std::string &name) {
    const std::lock_guard lock(mutex_);
    name_ = name;
  }
  std::string name() const {
    const std::lock_guard lock(mutex_);
    return name_;
  }

 private:
  mutable std::mutex mutex_;
  std::string name_;
};

struct Outcome {
  std::vector<std::pair<std::filesystem::path, int>> failed;  // and the errno
  std::vector<std::filesystem::path> made;                    // what is new now
  bool stopped = false;
};

Outcome do_work(const Work &work, Progress &progress);

// Those that have a namesake in the folder they are to go to.
std::vector<std::filesystem::path> clashes(const Work &work);

struct TreeSize {
  std::uint64_t bytes = 0, files = 0;
};
// Of a file, or a folder with all in it.
TreeSize measure(const std::filesystem::path &file, const std::atomic<bool> &stop);

}  // namespace nexo
