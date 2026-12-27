// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A terminal and the program in it: one tab.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "child.hpp"
#include "options.hpp"
#include "vt/terminal.hpp"

namespace nexo {

class Session {
 public:
  // `news` is called by another thread when there is something new to look at,
  // once until take_news().
  Session(const std::vector<std::string> &command, const std::string &folder, Child::Size size,
          const Options &options, const vt::Palette &palette, std::function<void()> news);

  // The terminal, held for as long as this lives. It waits for no more than
  // the text that is being read right now.
  class Hold {
   public:
    explicit Hold(Session &session);
    vt::Terminal *operator->() const { return &session_.terminal_; }
    vt::Terminal &operator*() const { return session_.terminal_; }

   private:
    Session &session_;
    std::unique_lock<std::mutex> lock_;
  };
  Hold hold() { return Hold(*this); }

  bool take_news() { return news_told_.exchange(false); }
  bool ended() const { return ended_; }
  void send(std::string_view bytes) { child_.send(bytes); }
  void resize(Child::Size size);
  bool busy() const { return !ended_ && child_.busy(); }
  std::string folder();

  // Kept by the window, so it needs to ask only when there is something new.
  std::string title;
  bool wants_look = false;  // it rang while another tab was shown

 private:
  void got(std::string_view bytes);
  void tell();

  std::mutex mutex_;
  std::atomic<int> waiting_ = 0;
  vt::Terminal terminal_;
  std::function<void()> news_;
  std::atomic<bool> news_told_ = false, ended_ = false;
  Child child_;  // the last: its thread uses the others
};

}  // namespace nexo
