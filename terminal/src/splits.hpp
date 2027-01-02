// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How the terminals of a tab share its room: a part is one terminal, or two
// parts beside or above each other. Without the toolkit.
#pragma once

#include <memory>
#include <vector>

namespace nexo {

struct Area {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Area &) const = default;
};

enum class Way { Left, Right, Up, Down };

class Splits {
 public:
  static constexpr int kBorder = 5;  // between two terminals

  explicit Splits(int first) : root_(std::make_unique<Node>()) { root_->terminal = first; }

  // `added` gets half of the room of `at`, on the right or below.
  void split(int at, int added, bool below);
  void remove(int terminal);  // the one beside it gets its room; the last one stays

  struct Part {
    int terminal;
    Area area;
  };
  std::vector<Part> parts(Area all) const;  // from the top left
  struct Border {
    Area area;
    bool below = false;  // what it is between stands above each other
  };
  std::vector<Border> borders(Area all) const;
  void drag(std::size_t border, int position, Area all);  // to this x or y
  // The border at that side of a terminal, or at the other one, goes that way.
  void grow(int terminal, Way way, int step, Area all);
  int neighbour(int terminal, Way way, Area all) const;  // -1: none

 private:
  struct Node {
    int terminal = -1;  // or, if it is split:
    bool below = false;
    double share = 0.5;  // of the first
    std::unique_ptr<Node> first, second;
  };
  static Area area_of(const Node &node, bool second, Area all);
  static Area border_of(const Node &node, Area all);
  static void place(Node &node, int position, Area all);
  template <typename Visit>
  static void walk(Node &node, Area all, const Visit &visit);
  static std::unique_ptr<Node> *find(std::unique_ptr<Node> &node, int terminal, std::vector<Node *> &above);

  std::unique_ptr<Node> root_;
};

}  // namespace nexo
