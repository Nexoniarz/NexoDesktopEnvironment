// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the pages of the calculator are made of.
#pragma once

#include <NTK/N_Group.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "expression.hpp"

class N_Button;

namespace nexo {

// What all pages know.
struct Session {
  struct Past {
    std::string text, result, brief;  // "a = 2/3", "0.66666666666666666666666666666667", "0.66666666666667"
  };
  Variables variables;
  std::vector<Past> past;  // the newest first; only until the window is closed
  Angle angle = Angle::Degrees;
  bool comma = false;  // is the decimal point here
  char point() const { return comma ? ',' : '.'; }
};

std::string error_text(const CalcError &error);

// "1 234 567.89" with narrow spaces, for reading only.
std::string with_groups(const std::string &number);

void draw_words(const std::string &text, int x, int y, int w, int h, Relief_Type type, Relief_Role role, N_Align align = NTK_ALIGN_LEFT);

// The line one writes in. After a result the next digit begins anew, and a sign goes on with it.
class Entry : public N_Input {
 public:
  Entry(std::function<void()> changed, std::function<void()> entered);

  void on_copy(std::function<std::string()> result) { result_ = std::move(result); }  // when nothing is chosen
  void put(std::string_view text);  // as if typed
  void set(const std::string &text);
  void back();
  void done() { done_ = true; }
  bool is_done() const { return done_; }
  int handle(int event) override;

 private:
  static bool event_is_for_window(int key);
  bool press_key();
  void begin_anew(std::string_view typed);

  std::function<void()> changed_, entered_;
  std::function<std::string()> result_;
  bool done_ = false;
};

struct Key {
  std::string label, text;            // what it writes; or
  std::function<void()> run = {};     // what it does
  Relief_Style style = RELIEF_STYLE_QUIET;
  int span = 1;
  std::string tip = {};
};

// Keys in rows of equal width. The keyboard's focus stays in the entry.
class Keypad : public N_Group {
 public:
  Keypad(Entry &entry, int columns, const std::vector<Key> &keys);
  void resize(int x, int y, int w, int h) override;
  N_Button &key(std::size_t index) { return *buttons_[index]; }

 private:
  int columns_;
  std::vector<int> spans_;
  std::vector<N_Button *> buttons_;
};

// The result, as large as it fits, with a line below for what there is to say. A click copies it.
class Result : public N_Widget {
 public:
  Result();
  void show_value(const std::string &value, const std::string &copied, const std::string &note, bool sure);
  void show_problem(const std::string &text);
  const std::string &copied() const { return copied_; }
  int handle(int event) override;

 protected:
  void draw() override;

 private:
  std::string value_, copied_, note_;
  bool sure_ = false;  // or only what would come out now
};

class Page : public N_Group {
 public:
  Page() : N_Group(0, 0, 10, 10) { box(NTK_FLAT_BOX); color(N_Relief::color(RELIEF_PLANE)); }
  void resize(int x, int y, int w, int h) override;
  virtual void begin_typing() = 0;

 protected:
  static constexpr int kPad = 12, kGap = 8, kLine = 36;
  virtual void place() = 0;
  void made();  // by the constructors, when all widgets are there

 private:
  bool made_ = false;
};

}  // namespace nexo
