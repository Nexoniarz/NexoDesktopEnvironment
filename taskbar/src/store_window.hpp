// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// About one program from Flatpak, and how to get it, or to be rid of it.
#pragma once

#include <NTK/N_Double_Window.H>

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "command.hpp"
#include "flatpak.hpp"

class N_Box;
class N_Button;
class N_Progress;

namespace nde {

class StoreWindow : public N_Double_Window {
 public:
  struct Host {
    std::function<void()> changed;  // it was installed, or removed
    std::function<void()> start;    // it is to be opened
  };
  StoreWindow(StoreProgram program, const std::string &icon, bool installed, Host host);

  void open();

 private:
  void ask_details();
  void fill(const std::map<std::string, std::string> &details);
  void work(const std::vector<std::string> &command, const std::string &what);
  void worked(const Command::Result &result);
  void stop();
  void look();  // the keys as they have to be now

  const StoreProgram program_;
  Host host_;
  bool installed_, working_ = false;
  std::unique_ptr<Command> command_;
  N_Group *facts_;
  N_Box *status_;
  N_Progress *progress_;
  N_Button *get_, *start_, *close_;
};

}  // namespace nde
