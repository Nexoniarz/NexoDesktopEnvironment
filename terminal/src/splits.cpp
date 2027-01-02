// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "splits.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace nexo {

namespace {
constexpr int kLeast = 40;  // of a terminal, in the toolkit's units, while there is room
}

Area Splits::area_of(const Node &node, bool second, Area all) {
  const int whole = node.below ? all.h : all.w;
  const int room = std::max(whole - kBorder, 0);
  const int first = std::clamp(static_cast<int>(std::lround(room * node.share)), 0, room);
  const int from = second ? first + kBorder : 0, length = second ? room - first : first;
  return node.below ? Area{all.x, all.y + from, all.w, length} : Area{all.x + from, all.y, length, all.h};
}

Area Splits::border_of(const Node &node, Area all) {
  const Area first = area_of(node, false, all);
  return node.below ? Area{all.x, all.y + first.h, all.w, kBorder} : Area{all.x + first.w, all.y, kBorder, all.h};
}

template <typename Visit>
void Splits::walk(Node &node, Area all, const Visit &visit) {
  visit(node, all);
  if (!node.first) return;
  walk(*node.first, area_of(node, false, all), visit);
  walk(*node.second, area_of(node, true, all), visit);
}

std::unique_ptr<Splits::Node> *Splits::find(std::unique_ptr<Node> &node, int terminal, std::vector<Node *> &above) {
  if (!node->first) return node->terminal == terminal ? &node : nullptr;
  above.push_back(node.get());
  for (std::unique_ptr<Node> *part : {&node->first, &node->second})
    if (auto *found = find(*part, terminal, above)) return found;
  above.pop_back();
  return nullptr;
}

void Splits::split(int at, int added, bool below) {
  std::vector<Node *> above;
  auto *place = find(root_, at, above);
  if (!place) return;
  auto node = std::make_unique<Node>();
  node->below = below;
  node->first = std::move(*place);
  node->second = std::make_unique<Node>();
  node->second->terminal = added;
  *place = std::move(node);
}

void Splits::remove(int terminal) {
  std::vector<Node *> above;
  const auto *place = find(root_, terminal, above);
  if (!place || above.empty()) return;
  Node &parent = *above.back();
  std::unique_ptr<Node> stays = std::move(place == &parent.first ? parent.second : parent.first);
  parent = std::move(*stays);
}

std::vector<Splits::Part> Splits::parts(Area all) const {
  std::vector<Part> out;
  walk(*root_, all, [&out](const Node &node, Area area) {
    if (!node.first) out.push_back({node.terminal, area});
  });
  return out;
}

std::vector<Splits::Border> Splits::borders(Area all) const {
  std::vector<Border> out;
  walk(*root_, all, [&out](const Node &node, Area area) {
    if (node.first) out.push_back({border_of(node, area), node.below});
  });
  return out;
}

void Splits::place(Node &node, int position, Area all) {
  const int room = (node.below ? all.h : all.w) - kBorder, from = node.below ? all.y : all.x;
  if (room <= 0) return;
  const int least = std::min(kLeast, room / 2);
  node.share = static_cast<double>(std::clamp(position - from, least, room - least)) / room;
}

void Splits::drag(std::size_t border, int position, Area all) {
  std::size_t i = 0;
  walk(*root_, all, [&](Node &node, Area area) {
    if (node.first && i++ == border) place(node, position, area);
  });
}

void Splits::grow(int terminal, Way way, int step, Area all) {
  std::vector<Node *> above;
  if (!find(root_, terminal, above)) return;
  const bool below = way == Way::Up || way == Way::Down;
  const auto nearest = std::find_if(above.rbegin(), above.rend(), [below](const Node *n) { return n->below == below; });
  if (nearest == above.rend()) return;
  walk(*root_, all, [&](Node &node, Area area) {
    if (&node != *nearest) return;
    const Area now = border_of(node, area);
    place(node, (below ? now.y : now.x) + (way == Way::Left || way == Way::Up ? -step : step), area);
  });
}

int Splits::neighbour(int terminal, Way way, Area all) const {
  const std::vector<Part> parts = this->parts(all);
  const auto own = std::ranges::find(parts, terminal, &Part::terminal);
  if (own == parts.end()) return -1;
  const Area &a = own->area;
  int best = -1, longest = 0;
  for (const Part &part : parts) {
    const Area &b = part.area;
    const bool beside = way == Way::Left    ? b.x + b.w + kBorder == a.x
                        : way == Way::Right ? a.x + a.w + kBorder == b.x
                        : way == Way::Up    ? b.y + b.h + kBorder == a.y
                                            : a.y + a.h + kBorder == b.y;
    // The one that shares the longest edge with it.
    const int shared = way == Way::Left || way == Way::Right ? std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y)
                                                             : std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
    if (!beside || shared <= longest) continue;
    longest = shared;
    best = part.terminal;
  }
  return best;
}

}  // namespace nexo
