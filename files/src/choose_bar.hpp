// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Below the files while they are chosen for another program: the name to save
// as, which kinds are shown, and the keys that end it.
#pragma once

#include <NTK/N_Group.H>

#include <functional>
#include <string>

#include "file_question.hpp"

class N_Button;
class N_Choice;
class N_Input;

namespace nexo {

class ChooseBar : public N_Group {
 public:
  struct Host {
    std::function<void()> accept, cancel, filter_changed;
  };
  ChooseBar(const nde::FileQuestion &question, Host host);

  int height() const;
  std::string name() const;
  void name(const std::string &name);
  void edit_name();  // with the part before the ending selected
  std::size_t filter() const;
  void can_accept(bool can);
  void resize(int x, int y, int w, int h) override;

 private:
  N_Input *name_ = nullptr;     // to save
  N_Choice *filter_ = nullptr;  // if there are any
  N_Button *accept_, *cancel_;
};

}  // namespace nexo
