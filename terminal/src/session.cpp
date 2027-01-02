// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "session.hpp"

namespace nexo {

Session::Hold::Hold(Session &session) : session_(session) {
  // A mutex isn't fair: a program that writes all the time would keep it.
  ++session.waiting_;
  lock_ = std::unique_lock(session.mutex_);
  --session.waiting_;
  session.waiting_.notify_all();
}

Session::Session(const Child::Command &command, const std::string &folder, Child::Size size,
                 const Options &options, const vt::Palette &palette, std::function<void()> news)
    : terminal_(size.columns, size.rows, options.history),
      news_(std::move(news)),
      child_(command, folder, size, [this](std::string_view bytes) { got(bytes); },
             [this] {
               ended_ = true;
               tell();
             }) {
  const Hold terminal = hold();
  terminal->set_palette(palette);
  terminal->set_habits(options.habits);
}

void Session::tell() {
  if (!news_told_.exchange(true)) news_();
}

void Session::got(std::string_view bytes) {
  constexpr std::size_t kPart = std::size_t{4} << 10;  // the window waits for no more than this
  std::string reply;
  while (!bytes.empty()) {
    for (int waiting = waiting_; waiting > 0; waiting = waiting_) waiting_.wait(waiting);
    const std::lock_guard lock(mutex_);
    const std::string_view part = bytes.substr(0, kPart);
    terminal_.write(part);
    bytes.remove_prefix(part.size());
    reply += terminal_.take_reply();
  }
  child_.send(reply);
  tell();
}

void Session::resize(Child::Size size) {
  hold()->resize(size.columns, size.rows, child_.at_prompt());
  child_.resize(size);
}

std::string Session::folder() {
  std::string told = hold()->folder();
  return told.empty() ? child_.folder() : told;
}

}  // namespace nexo
