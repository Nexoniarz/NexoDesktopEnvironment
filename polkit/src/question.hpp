// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window that asks for a password.
#pragma once

#include <NTK/N_Secret_Input.H>

#include <memory>
#include <string>
#include <vector>

#include "form.hpp"
#include "helper.hpp"

class N_Choice;

namespace nde {

class Question {
 public:
  // `people` are the names of those who may allow it, the first being chosen.
  Question(const std::vector<std::string> &places, std::string message, std::vector<std::string> people, std::string cookie);

  bool ask();  // until it is allowed or given up
  void stop();
  const std::string &cookie() const { return cookie_; }

 private:
  void begin();
  void hear(const Word &word);
  void ask_for(const std::string &prompt, bool secret);
  void answer();
  void say(const std::string &text);
  std::string person() const;

  const std::vector<std::string> places_, people_;
  const std::string cookie_;
  Form form_;
  N_Choice *who_ = nullptr;
  N_Secret_Input *password_ = nullptr;
  std::unique_ptr<Helper> helper_;
  bool wanted_ = false;    // the helper waits for an answer
  bool ready_ = false;     // the user has given one before that
  bool answered_ = false;  // in this attempt
  bool allowed_ = false, over_ = false;
};

}  // namespace nde
