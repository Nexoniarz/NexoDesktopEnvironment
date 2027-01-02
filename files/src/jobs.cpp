// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "jobs.hpp"

#include <NTK/N_Task.H>

#include <utility>

namespace nexo {

Jobs::~Jobs() {
  stop();
  if (thread_.joinable()) thread_.join();
}

void Jobs::add(Work work) {
  waiting_.push_back(std::move(work));
  next();
}

void Jobs::stop() {
  waiting_.clear();
  if (progress_) progress_->stop = true;
}

void Jobs::next() {
  if (busy() || waiting_.empty()) return;
  work_ = std::make_shared<Work>(std::move(waiting_.front()));
  waiting_.pop_front();
  progress_ = std::make_shared<Progress>();
  thread_ = std::thread([this, work = work_, progress = progress_, alive = std::weak_ptr<bool>(alive_)] {
    auto outcome = std::make_shared<Outcome>(do_work(*work, *progress));
    // Looked at in the main thread, where this object ends.
    N_Task::post([this, alive, outcome] {
      if (!alive.expired()) finished(*outcome);
    });
  });
}

void Jobs::finished(const Outcome &outcome) {
  thread_.join();
  const auto work = std::exchange(work_, nullptr);
  progress_.reset();
  next();  // before `done`, which may ask the user something
  done_(*work, outcome);
}

}  // namespace nexo
