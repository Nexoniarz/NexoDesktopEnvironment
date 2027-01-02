// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Work with files, one after the other, on a thread of its own.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <thread>

#include "work.hpp"

namespace nexo {

class Jobs {
 public:
  // `done` comes from the event loop.
  explicit Jobs(std::function<void(const Work &, const Outcome &)> done) : done_(std::move(done)) {}
  ~Jobs();  // stops, and waits until nothing is left half done
  Jobs(const Jobs &) = delete;
  Jobs &operator=(const Jobs &) = delete;

  void add(Work work);
  void stop();  // the one at work; the others too
  bool busy() const { return progress_ != nullptr; }
  // Of the one at work.
  const Progress &progress() const { return *progress_; }
  const Work &work() const { return *work_; }

 private:
  void next();
  void finished(const Outcome &outcome);

  std::function<void(const Work &, const Outcome &)> done_;
  std::deque<Work> waiting_;
  std::shared_ptr<Work> work_;
  std::shared_ptr<Progress> progress_;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::thread thread_;
};

}  // namespace nexo
