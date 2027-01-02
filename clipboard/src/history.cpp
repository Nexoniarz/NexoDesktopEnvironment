// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "history.hpp"

#include <algorithm>
#include <numeric>

namespace nde {

namespace {

constexpr std::size_t kShown = 1000;  // bytes of a text; nobody reads more in a list
constexpr std::size_t kShownFiles = 64U * 1024;  // of addresses, as all of the files are counted

std::size_t bytes_of(const Items &items) {
  return std::accumulate(items.begin(), items.end(), std::size_t{0}, [](std::size_t sum, const auto &i) { return sum + i->bytes.size(); });
}

const Item *find_item(const Items &items, xcb_atom_t target) {
  const auto it = std::ranges::find_if(items, [target](const auto &i) { return i->target == target; });
  return it == items.end() ? nullptr : it->get();
}

// Not in the middle of a letter, and without what ends a text in C.
std::string start_of(const Item &item, std::size_t most) {
  std::string text(item.bytes.begin(), item.bytes.begin() + static_cast<std::ptrdiff_t>(std::min(item.bytes.size(), most)));
  text.resize(std::min(text.find('\0'), text.size()));
  if (item.bytes.size() <= most) return text;
  constexpr unsigned kMask = 0xC0, kInside = 0x80;
  while (!text.empty() && (static_cast<unsigned char>(text.back()) & kMask) == kInside) text.pop_back();
  if (!text.empty() && (static_cast<unsigned char>(text.back()) & kInside) != 0) text.pop_back();
  return text;
}

bool same(const Items &a, const Items &b) {
  return std::ranges::equal(a, b, [](const auto &x, const auto &y) { return x == y || *x == *y; });
}

// Copied again by another program it may have other formats, but it is the same thing.
bool same_thing(const Copy &a, const Copy &b, const Targets &targets) {
  if (a.kind != b.kind || a.text != b.text) return false;
  const auto main_item = [&targets](const Copy &c) {
    if (c.kind == CopyKind::Picture) return c.item(targets.picture);
    if (c.kind == CopyKind::Files) return c.item(targets.files);
    for (const xcb_atom_t text : targets.texts)
      if (const Item *item = c.item(text)) return item;
    return static_cast<const Item *>(nullptr);
  };
  const Item *x = main_item(a), *y = main_item(b);
  return x && y && x->bytes == y->bytes;
}

}  // namespace

const Item *Copy::item(xcb_atom_t target) const { return find_item(items, target); }
std::size_t Copy::size() const { return bytes_of(items); }

void History::set(bool on, std::chrono::minutes keep) {
  on_ = on;
  keep_ = keep;
  if (!on) all_.clear();
}

bool History::add(const Items &items, Clock::time_point now) {
  if (!on_ || items.empty() || bytes_of(items) > kLargest) return false;
  Copy copy;
  copy.items = items;
  copy.when = now;
  if (const Item *files = find_item(items, targets_.files)) {
    copy.kind = CopyKind::Files;
    copy.text = start_of(*files, kShownFiles);
  } else {
    const auto text = std::ranges::find_if(targets_.texts, [&items](xcb_atom_t t) { return find_item(items, t) != nullptr; });
    if (text != targets_.texts.end()) copy.text = start_of(*find_item(items, *text), kShown);
    else if (find_item(items, targets_.picture)) copy.kind = CopyKind::Picture;
    else return false;  // nothing we could show
  }
  constexpr const char *kSpace = " \t\r\n";
  if (copy.kind != CopyKind::Picture && copy.text.find_first_not_of(kSpace) == std::string::npos) return false;
  const auto before = std::ranges::find_if(all_, [&](const Copy &c) { return same_thing(c, copy, targets_); });
  if (before != all_.end()) {
    copy.id = before->id;
    all_.erase(before);
  } else {
    copy.id = ++last_;
  }
  all_.push_front(std::move(copy));
  std::size_t sum = 0;
  for (std::size_t i = 0; i < all_.size(); ++i) {
    sum += all_[i].size();
    if (i < kMost && sum <= kMostBytes) continue;
    all_.resize(i);
    break;
  }
  return true;
}

bool History::take_back(const Items &items) {
  if (all_.empty() || items.empty() || !same(all_.front().items, items)) return false;
  all_.pop_front();
  return true;
}

bool History::forget(std::uint32_t id) {
  return std::erase_if(all_, [id](const Copy &c) { return c.id == id; }) > 0;
}

bool History::clear() {
  const bool any = !all_.empty();
  all_.clear();
  return any;
}

bool History::expire(Clock::time_point now) {
  if (keep_.count() == 0) return false;
  return std::erase_if(all_, [&](const Copy &c) { return c.when + keep_ <= now; }) > 0;
}

std::optional<History::Clock::time_point> History::next_end() const {
  if (all_.empty() || keep_.count() == 0) return std::nullopt;
  return all_.back().when + keep_;  // the oldest
}

const Copy *History::find(std::uint32_t id) const {
  const auto it = std::ranges::find(all_, id, &Copy::id);
  return it == all_.end() ? nullptr : &*it;
}

}  // namespace nde
