// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>

#include "text.hpp"

using namespace nde;

namespace {

int failures = 0;

void check(const std::string &got, const std::string &wanted, int line) {
  if (got == wanted) return;
  std::printf("line %d: got \"%s\", wanted \"%s\"\n", line, got.c_str(), wanted.c_str());
  ++failures;
}
#define CHECK_TEXT(got, wanted) check(got, wanted, __LINE__)

void test_plain_text() {
  CHECK_TEXT(plain_text("<b>Bold</b> &amp; <i>more</i>"), "Bold & more");
  CHECK_TEXT(plain_text("<a href=\"http://x/?a>b\">link</a>"), "b\">link");
  CHECK_TEXT(plain_text("one<br/>two"), "one\ntwo");
  CHECK_TEXT(plain_text("a < b, <bold>, <"), "a < b, <bold>, <");
  CHECK_TEXT(plain_text("&amp;lt;"), "&lt;");  // decoded once
  CHECK_TEXT(plain_text(" \n a\tb\x01\x1b[31m\r\n "), "a b[31m");
  CHECK_TEXT(plain_text("<b"), "<b");
  CHECK_TEXT(plain_text(""), "");
  // Cut inside "ą" (2 bytes): the whole character goes.
  const std::string cut = plain_text(std::string(4095, 'x') + "ą");
  CHECK_TEXT(cut, std::string(4095, 'x'));
}

void test_shorten() {
  const auto up_to = [](std::size_t n) {
    return [n](const std::string &s) { return s.size() <= n; };
  };
  CHECK_TEXT(shorten("short", up_to(10)), "short");
  CHECK_TEXT(shorten("one two three", up_to(11)), "one two…");
  CHECK_TEXT(shorten("oneverylongword", up_to(6)), "one…");
  CHECK_TEXT(shorten("ąęćżź", up_to(6)), "ą…");
  CHECK_TEXT(shorten("anything", up_to(0)), "…");
}

void test_local_path() {
  CHECK_TEXT(local_path("/a/b.png"), "/a/b.png");
  CHECK_TEXT(local_path("file:///a%20b/%C4%85.png"), "/a b/ą.png");
  CHECK_TEXT(local_path("file://localhost/a"), "/a");
  CHECK_TEXT(local_path("file://elsewhere/a"), "");
  CHECK_TEXT(local_path("file:///a%00b"), "");
  CHECK_TEXT(local_path("http://x/a"), "");
  CHECK_TEXT(local_path("mail-unread"), "");
  CHECK_TEXT(local_path("file:///100%"), "/100%");
}

}  // namespace

int main() {
  test_plain_text();
  test_shorten();
  test_local_path();
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
