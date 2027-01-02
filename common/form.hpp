// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A window with lines of fields, and two keys. It is open while run() lasts. It is as large as its
// texts need, and scrolls if the screen is too low for that.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_Flex.H>

#include <functional>
#include <string>
#include <vector>

namespace nde {

class Form : public N_Double_Window {
 public:
  // `name` is the one of the program, for the window manager.
  Form(const char *title, const char *name);

  void add_text(const std::string &text);  // in bold
  void add_hint(const std::string &text);
  void add_wide(N_Widget *field) { lines_.push_back({nullptr, field}); }  // without a name
  void hint(const std::string &text);      // instead of the last one's text

  template <class Field>
  Field *add(const char *name) {
    auto *field = new Field(0, 0, 0, 0);
    add_line(name, field);
    return field;
  }

  // Whether the user has pressed `accept`, with `good` having nothing against it.
  bool run(const char *accept, const std::function<bool()> &good);

 private:
  struct Line {
    N_Widget *name;  // none: the field is as wide as the form
    N_Widget *field;
  };
  void add_line(const char *name, N_Widget *field);
  N_Widget *make_lines();
  N_Widget *make_keys(const char *accept, const std::function<bool()> &good);

  std::vector<Line> lines_;
  bool accepted_ = false;
  N_Text *hint_ = nullptr;
};

}  // namespace nde
