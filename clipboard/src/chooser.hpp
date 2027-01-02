// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window with what was copied, to have it on the clipboard again. It is a
// program of its own while it is open, and asks the one that keeps it.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Task.H>

#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"
#include "settings_client.hpp"

class N_Box;
class N_Button;
class N_Scroll;

namespace nde {

class Chooser : public N_Double_Window {
 public:
  Chooser();
  ~Chooser() override;

  void open();  // on the screen with the pointer
  // Asks the one that is open to close; false if there is none.
  static bool close_other();
  int handle(int event) override;

 private:
  class Card;
  struct Entry {
    std::uint32_t id = 0;
    std::string kind, text;
    std::int64_t ago = 0;
    std::shared_ptr<N_RGB_Image> picture;
    bool asked = false;  // for the picture, or about the files
    // Of files:
    std::vector<std::string> icons;  // names for the picture of the first one, best first
    bool gone = false;               // the first isn't there any more
  };

  void load();
  void read(DBusMessage *answer);
  void refill();
  void look_for_pictures();
  void look_at_files();
  void choose(std::size_t index, const char *method);
  void forget(std::size_t index);
  void step(int by);
  bool press_key();

  std::unique_ptr<DBus> bus_;
  std::vector<Entry> all_;
  std::vector<Card *> cards_;
  std::size_t current_ = 0;
  bool there_ = false;  // nexo-clipboard has answered
  std::vector<N_Task> tasks_;
  N_Box *title_, *nothing_;
  N_Button *clear_, *turn_on_;
  N_Scroll *list_;
  SettingsClient settings_;
};

}  // namespace nde
