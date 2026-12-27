// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A window with lines of fields, and two keys. It is open while run() lasts.
#pragma once

#include <NTK/N_Box.H>
#include <NTK/N_Double_Window.H>

#include <functional>
#include <string>

namespace nde {

class Form : public N_Double_Window {
 public:
  // `name` is the one of the program, for the window manager.
  Form(const char *title, const char *name);

  void add_text(const std::string &text);              // in bold
  void add_hint(const std::string &text, int lines = 1);
  void hint(const std::string &text);                  // instead of the last one's text

  template <class Field>
  Field *add(const char *name) {
    add_name(name);
    auto *field = new Field(kEdge + kName, below_, kWidth - 2 * kEdge - kName, kLine);
    below_ += kLine + kGap;
    return field;
  }

  // Whether the user has pressed `accept`, with `good` having nothing against it.
  bool run(const char *accept, const std::function<bool()> &good);

 private:
  static constexpr int kWidth = 500, kEdge = 20, kName = 150, kLine = 36, kGap = 10, kKeyWidth = 120;
  void add_name(const char *name);
  N_Box *add_line(int height, const std::string &text, N_Font font);

  int below_ = kEdge;
  bool accepted_ = false;
  N_Box *hint_ = nullptr;
};

}  // namespace nde
