// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The pages: calculating, numbers of computers, graphs and units.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include "bits.hpp"
#include "parts.hpp"
#include "units.hpp"

class N_Choice;
class N_Scroll;
class N_Segmented;

namespace nexo {

class CalculatorPage : public Page {
 public:
  explicit CalculatorPage(Session &session);
  void begin_typing() override { entry_->take_focus(); }
  void show_past(bool on);
  void set_angle(Angle angle);
  bool shows_past() const { return past_on_; }

 private:
  class PastList;
  void place() override;
  void look();   // what would come out now
  void enter();
  void more_functions();
  void fill_past();

  Session &session_;
  bool past_on_ = true;
  N_Segmented *angle_;
  Entry *entry_;
  Result *result_;
  Keypad *keys_;
  N_Scroll *past_;
  PastList *list_;
  N_Button *clear_;
};

class ProgrammerPage : public Page {
 public:
  ProgrammerPage();
  void begin_typing() override { entry_->take_focus(); }
  int base() const { return base_; }
  int bits() const { return word_.bits; }
  void set(int base, int bits);  // from the options; what it doesn't have is ignored

 private:
  class Lines;
  class Bits;
  void place() override;
  void look();
  void enter();
  void choose_base(int base);
  void take(std::uint64_t value);  // writes it in the base
  void fit_keys();

  int base_ = 10;
  Word word_;
  std::uint64_t value_ = 0, ans_ = 0;
  N_Segmented *width_;
  Entry *entry_;
  Lines *lines_;
  Bits *bits_;
  N_Widget *problem_;
  Keypad *keys_;
};

class GraphPage : public Page {
 public:
  static constexpr std::size_t kCurves = 4;
  explicit GraphPage(const Session &session);
  void begin_typing() override { entries_[0]->take_focus(); }
  std::string function(std::size_t index) const { return entries_[index]->value(); }
  void set_function(std::size_t index, const std::string &text) { entries_[index]->set(text); }

 private:
  class Plot;
  void place() override;
  void look(std::size_t index);

  const Session &session_;
  std::array<Entry *, kCurves> entries_{};
  std::array<std::unique_ptr<Expression>, kCurves> curves_;
  std::array<N_Widget *, kCurves> marks_{};
  N_Widget *hint_;
  N_Button *home_;
  Plot *plot_;
};

class UnitsPage : public Page {
 public:
  explicit UnitsPage(const Session &session);
  void begin_typing() override;
  const char *kind() const { return unit_kinds()[kind_].id; }
  void set_kind(std::string_view id);

 private:
  class UnitList;
  void place() override;
  void choose_kind(std::size_t index);
  void look();

  const Session &session_;
  std::size_t kind_ = 0;
  N_Choice *kinds_, *units_;
  Entry *amount_;
  N_Widget *problem_;
  N_Scroll *scroll_;
  UnitList *list_;
};

}  // namespace nexo
