// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>
#include <string>

#include "history.hpp"

using namespace nde;
using std::chrono::minutes;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

constexpr xcb_atom_t kUtf8 = 1, kPlain = 2, kHtml = 3, kFiles = 4, kPicture = 5;
const Targets kTargets{{kUtf8, kPlain}, kFiles, kPicture};
const auto kStart = History::Clock::time_point{};

std::shared_ptr<const Item> item(xcb_atom_t target, const std::string &bytes) {
  return std::make_shared<const Item>(Item{target, target, 8, {bytes.begin(), bytes.end()}});
}
Items text(const std::string &bytes) { return {item(kUtf8, bytes)}; }

void test_order_and_kinds() {
  History h(kTargets);
  CHECK(!h.add(text("a"), kStart) && h.all().empty());  // off until somebody says so
  h.set(true, minutes(0));
  CHECK(h.add(text("a"), kStart) && h.add(text("b"), kStart));
  CHECK(h.all().size() == 2 && h.all()[0].text == "b");
  const std::uint32_t id = h.all()[1].id;
  CHECK(h.add({item(kPlain, "a"), item(kHtml, "<b>a</b>")}, kStart));  // the same with other formats
  CHECK(h.all().size() == 2 && h.all()[0].text == "a" && h.all()[0].items.size() == 2 && h.all()[0].id == id);
  CHECK(h.add({item(kUtf8, "/x"), item(kFiles, "file:///x")}, kStart) && h.all()[0].kind == CopyKind::Files);
  CHECK(h.add({item(kPicture, "png1")}, kStart) && h.add({item(kPicture, "png2")}, kStart) && h.all().size() == 5);
  CHECK(h.all()[0].kind == CopyKind::Picture && h.all()[0].text.empty());
  for (const Items &nothing : {Items{}, text(""), text(" \n\t"), Items{item(kHtml, "<i>")}}) CHECK(!h.add(nothing, kStart));
}

void test_forgetting() {
  History h(kTargets);
  h.set(true, minutes(10));
  h.add(text("a"), kStart);
  h.add(text("b"), kStart + minutes(5));
  CHECK(h.next_end() == kStart + minutes(10));
  CHECK(!h.expire(kStart + minutes(9)) && h.expire(kStart + minutes(10)) && h.all().size() == 1);
  CHECK(!h.forget(999) && h.forget(h.all()[0].id) && h.all().empty() && !h.next_end() && !h.clear());
  h.add(text("secret"), kStart);
  CHECK(!h.take_back(text("other")) && h.take_back(text("secret")) && h.all().empty() && !h.take_back(text("secret")));
  h.add(text("a"), kStart);
  h.set(false, minutes(10));
  CHECK(h.all().empty());
}

void test_limits() {
  History h(kTargets);
  h.set(true, minutes(0));
  for (std::size_t i = 0; i < 2 * History::kMost; ++i) h.add(text(std::to_string(i)), kStart);
  CHECK(h.all().size() == History::kMost && h.all()[0].text == std::to_string(2 * History::kMost - 1));
  CHECK(!h.add(text(std::string(History::kLargest + 1, 'x')), kStart) && h.add(text(std::string(History::kLargest, 'x')), kStart));
  for (const char c : {'a', 'b', 'c', 'd', 'e'}) h.add(text(std::string(History::kLargest, c)), kStart);
  std::size_t sum = 0;
  for (const Copy &c : h.all()) sum += c.size();
  CHECK(sum <= History::kMostBytes && h.all().size() == History::kMostBytes / History::kLargest);
}

void test_start_of_text() {
  History h(kTargets);
  h.set(true, minutes(0));
  std::string umlauts;
  for (int i = 0; i < 2000; ++i) umlauts += "ż";
  h.add(text("x" + umlauts), kStart);
  CHECK(h.all()[0].text.size() == 999);  // no half of a letter at the end
  h.add(text(std::string("a\0b", 3)), kStart);
  CHECK(h.all()[0].text == "a");
}

}  // namespace

int main() {
  test_order_and_kinds();
  test_forgetting();
  test_limits();
  test_start_of_text();
  return failures == 0 ? 0 : 1;
}
