// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Taking text out of a terminal: selections, words, addresses, a search.
#include <algorithm>
#include <array>
#include <cwctype>
#include <iterator>

#include "terminal.hpp"

namespace nexo::vt {

namespace {

// Lines that wrapped are read as one; each letter knows its place.
struct Reading {
  std::u32string text;
  std::vector<Place> places;
  std::int64_t next = 0;  // the line after them
};

bool in_address(char32_t c) {
  constexpr std::u32string_view kSigns = U"-._~:/?#[]@!$&'()*+,;=%";
  return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || (c >= 0xa0 && !box_lines(c)) ||
         kSigns.find(c) != std::u32string_view::npos;
}

char32_t folded(char32_t c) { return static_cast<char32_t>(std::towlower(static_cast<std::wint_t>(c))); }

template <typename LineAt>
Reading read_from(std::int64_t first, std::int64_t end, const LineAt &line_at,
                  const std::vector<std::u32string> &clusters) {
  Reading out;
  std::int64_t n = first;
  for (bool more = true; more && n < end; ++n) {
    const Line &line = line_at(n);
    for (std::size_t x = 0; x < line.cells.size(); ++x) {
      const Cell &cell = line.cells[x];
      if (cell.attributes & kWideRest) continue;
      out.text += is_cluster(cell.ch) ? clusters[cell.ch - kClusters][0] : cell.ch && cell.ch < kTiles ? cell.ch : U' ';
      out.places.push_back({n, static_cast<int>(x)});
    }
    more = line.wrapped;
  }
  out.next = n;
  return out;
}

std::size_t index_of(const Reading &reading, Place at) {
  const auto it = std::ranges::upper_bound(reading.places, at);
  return it == reading.places.begin() ? 0 : static_cast<std::size_t>(it - reading.places.begin()) - 1;
}

}  // namespace

std::string Terminal::text(Place from, Place to, bool block) const {
  std::string out;
  if (to < from && !block) std::swap(from, to);
  const int left = block ? std::min(from.column, to.column) : 0, right = std::max(from.column, to.column);
  const std::int64_t first = std::max(std::min(from.line, to.line), dropped_);
  const std::int64_t last = std::min(std::max(from.line, to.line), dropped_ + line_count() - 1);
  for (std::int64_t n = first; n <= last; ++n) {
    const Line &line = this->line(static_cast<int>(n - dropped_));
    int begin = block ? left : n == from.line ? from.column : 0;
    int end = block ? right : n == to.line ? to.column : columns_ - 1;
    begin = std::clamp(begin, 0, columns_ - 1);
    end = std::clamp(end, 0, columns_ - 1);
    const bool goes_on = line.wrapped && !block && end == columns_ - 1;
    if (!goes_on)
      while (end >= begin && (line.cells[static_cast<std::size_t>(end)].ch == 0 || line.cells[static_cast<std::size_t>(end)].ch >= kTiles) &&
             !(line.cells[static_cast<std::size_t>(end)].attributes & kWideRest))
        --end;
    for (int x = begin; x <= end; ++x) {
      const Cell &cell = line.cells[static_cast<std::size_t>(x)];
      if (cell.attributes & kWideRest) continue;
      for (const char32_t c : letter_text(cell)) append_utf8(out, c);
    }
    if (n < last && !goes_on) out += '\n';
  }
  return out;
}

std::pair<Place, Place> Terminal::line_at(Place at) const {
  std::int64_t first = std::clamp(at.line, dropped_, dropped_ + line_count() - 1), last = first;
  const auto wraps = [this](std::int64_t n) { return line(static_cast<int>(n - dropped_)).wrapped; };
  while (first > dropped_ && wraps(first - 1)) --first;
  while (last + 1 < dropped_ + line_count() && wraps(last)) ++last;
  return {{first, 0}, {last, columns_ - 1}};
}

std::pair<Place, Place> Terminal::word_at(Place at) const {
  const Reading reading = read_from(line_at(at).first.line, dropped_ + line_count(),
                                    [this](std::int64_t n) -> const Line & { return line(static_cast<int>(n - dropped_)); }, clusters_);
  std::size_t first = index_of(reading, at), last = first;
  const auto in_word = [this](char32_t c) { return c != 0 && habits_.word_ends.find(c) == std::u32string::npos; };
  if (!in_word(reading.text[first])) return {reading.places[first], reading.places[first]};
  while (first > 0 && in_word(reading.text[first - 1])) --first;
  while (last + 1 < reading.text.size() && in_word(reading.text[last + 1])) ++last;
  return {reading.places[first], reading.places[last]};
}

std::string Terminal::link_at(Place at, Place *from, Place *to) const {
  // One that a program made is as long as places beside each other have it.
  const std::int64_t end_line = dropped_ + line_count();
  if (at.line >= dropped_ && at.line < end_line && at.column >= 0 && at.column < columns_) {
    const auto number_at = [this](Place p) {
      return line(static_cast<int>(p.line - dropped_)).cells[static_cast<std::size_t>(p.column)].link;
    };
    const std::uint16_t number = number_at(at);
    if (number > 0 && number <= links_.size()) {
      Place first = at, last = at;
      const auto before = [&](Place p) { return p.column > 0 ? Place{p.line, p.column - 1} : Place{p.line - 1, columns_ - 1}; };
      const auto after = [&](Place p) { return p.column < columns_ - 1 ? Place{p.line, p.column + 1} : Place{p.line + 1, 0}; };
      while (before(first).line >= dropped_ && number_at(before(first)) == number) first = before(first);
      while (after(last).line < end_line && number_at(after(last)) == number) last = after(last);
      if (from) *from = first;
      if (to) *to = last;
      return links_[number - 1U];
    }
  }
  const Reading reading = read_from(line_at(at).first.line, dropped_ + line_count(),
                                    [this](std::int64_t n) -> const Line & { return line(static_cast<int>(n - dropped_)); }, clusters_);
  const std::size_t here = index_of(reading, at);
  if (!in_address(reading.text[here])) return {};
  std::size_t first = here, end = here + 1;
  while (first > 0 && in_address(reading.text[first - 1])) --first;
  while (end < reading.text.size() && in_address(reading.text[end])) ++end;
  const std::u32string_view all = std::u32string_view(reading.text).substr(first, end - first);
  constexpr std::array<std::u32string_view, 5> kKinds{U"https://", U"http://", U"ftp://", U"file://", U"mailto:"};
  for (const std::u32string_view kind : kKinds) {
    const std::size_t start = all.rfind(kind, here - first);
    if (start == std::u32string_view::npos) continue;
    std::u32string_view link = all.substr(start);
    // What ends a sentence or closes a bracket isn't a part of it.
    while (link.size() > kind.size()) {
      const char32_t c = link.back();
      const bool closes = (c == U')' && std::ranges::count(link, U')') > std::ranges::count(link, U'(')) ||
                          (c == U']' && std::ranges::count(link, U']') > std::ranges::count(link, U'['));
      if (!closes && std::u32string_view(U".,;:!?'").find(c) == std::u32string_view::npos) break;
      link.remove_suffix(1);
    }
    if (link.size() == kind.size() || first + start + link.size() <= here) continue;
    if (from) *from = reading.places[first + start];
    if (to) *to = reading.places[first + start + link.size() - 1];
    std::string out;
    for (const char32_t c : link) append_utf8(out, c);
    return out;
  }
  return {};
}

std::vector<Terminal::Name> Terminal::names_at(Place at) const {
  constexpr std::size_t kMostEdges = 6;     // on each side: no more than 36 names
  constexpr std::size_t kLongest = 1024;    // letters to a side; paths are shorter
  constexpr std::u32string_view kBefore = U" \t'\"`()[]{}<>=:,;|", kAfter = U" \t'\"`()[]{}<>:,;|*@";
  if (at.line < dropped_ || at.line >= dropped_ + line_count()) return {};
  const Reading reading = read_from(line_at(at).first.line, dropped_ + line_count(),
                                    [this](std::int64_t n) -> const Line & { return line(static_cast<int>(n - dropped_)); }, clusters_);
  const std::u32string &text = reading.text;
  const std::size_t here = index_of(reading, at);
  const auto is_in = [](std::u32string_view signs, char32_t c) { return signs.find(c) != std::u32string_view::npos || box_lines(c); };
  if (here >= text.size() || text[here] == U' ') return {};
  std::vector<std::size_t> starts, ends;
  for (std::size_t i = here + 1; i-- > 0 && here - i < kLongest && starts.size() < kMostEdges;)
    if (text[i] != U' ' && (i == 0 || is_in(kBefore, text[i - 1]))) starts.push_back(i);
  for (std::size_t i = here + 1; i <= text.size() && i - here < kLongest && ends.size() < kMostEdges; ++i) {
    if (text[i - 1] == U' ') continue;
    const bool last = i == text.size() || is_in(kAfter, text[i]);
    // The dot that ends a sentence.
    const bool sentence = !last && text[i] == U'.' && (i + 1 == text.size() || text[i + 1] == U' ');
    if (last || sentence) ends.push_back(i);
  }
  std::vector<Name> out;
  for (const std::size_t start : starts)
    for (const std::size_t end : ends) {
      Name name{.text = {}, .from = reading.places[start], .to = reading.places[end - 1]};
      for (std::size_t i = start; i < end; ++i) append_utf8(name.text, text[i]);
      out.push_back(std::move(name));
    }
  std::ranges::stable_sort(out, std::ranges::greater{}, [](const Name &name) { return name.text.size(); });
  return out;
}

std::optional<std::pair<Place, Place>> Terminal::find(std::u32string_view wanted, Place from, bool backwards) const {
  if (wanted.empty()) return std::nullopt;
  std::u32string goal(wanted);
  std::ranges::transform(goal, goal.begin(), folded);
  const std::int64_t end = dropped_ + line_count();
  const auto at = [this](std::int64_t n) -> const Line & { return line(static_cast<int>(n - dropped_)); };
  from.line = std::clamp(from.line, dropped_, end - 1);
  std::int64_t n = line_at(from).first.line;
  while (true) {
    Reading reading = read_from(n, end, at, clusters_);
    std::ranges::transform(reading.text, reading.text.begin(), folded);
    std::size_t found = std::u32string::npos;
    if (backwards) {
      for (std::size_t i = reading.text.find(goal); i != std::u32string::npos && reading.places[i] < from;
           i = reading.text.find(goal, i + 1))
        found = i;
    } else {
      found = reading.text.find(goal);
      while (found != std::u32string::npos && reading.places[found] < from) found = reading.text.find(goal, found + 1);
    }
    if (found != std::u32string::npos) return std::pair{reading.places[found], reading.places[found + goal.size() - 1]};
    if (backwards) {
      if (n <= dropped_) return std::nullopt;
      n = line_at({n - 1, 0}).first.line;
    } else {
      if (reading.next >= end) return std::nullopt;
      n = reading.next;
    }
  }
}

}  // namespace nexo::vt
