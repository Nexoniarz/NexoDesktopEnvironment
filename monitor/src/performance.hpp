// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The last minute of the processor, the memory, drives, networks and graphics
// cards, as curves.
#pragma once

#include <NTK/N_Group.H>

#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "colours.hpp"
#include "system_info.hpp"
#include "usage.hpp"

class N_Button;
class N_Scroll;

namespace nexo {

struct Curve {
  std::string title;
  std::deque<double> values, others;  // the others are a thinner line
  bool rate = false;                  // bytes a second; else 0 to 1
  double most() const;
};

struct Part {
  std::string id, title, name, brief;  // the name is the maker's; the brief one is under the title
  nde::Hue hue = nde::Hue::Blue;
  std::vector<Curve> curves;           // the first is also on its card
  std::vector<Curve> each;             // processors
  std::vector<std::pair<std::string, std::string>> facts;
};

std::string percent_text(double share);
std::string rate_text(double bytes);

class Performance : public N_Group {
 public:
  Performance(int x, int y, int w, int h, bool each, std::function<void(bool)> each_changed);

  void add(const Now &now);
  void hardware(const nde::HardwareInfo &info) { hardware_ = info; }
  void step(int by);  // to the next part
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  class PartCard;
  class Detail;

  Part &part(const std::string &id);
  void add_processor(const Now &now);
  void add_memory(const Now &now);
  void show_parts();
  void choose(std::size_t part);
  bool has_each() const;
  void place();

  std::vector<Part> parts_;
  std::vector<std::string> touched_;  // by the last figures; others are gone
  std::string chosen_ = "processor";
  bool each_;
  nde::HardwareInfo hardware_;
  N_Scroll *list_;
  Detail *detail_;
  N_Button *each_key_;
  std::vector<PartCard *> cards_;
};

}  // namespace nexo
