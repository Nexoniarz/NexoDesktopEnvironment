// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// How fast the terminal takes text, in megabytes a second, without a window.
#include <chrono>
#include <cstdio>
#include <string>

#include "vt/terminal.hpp"

int main() {
  constexpr std::size_t kSize = std::size_t{64} << 20, kPart = std::size_t{64} << 10;
  const struct {
    const char *name, *line;
  } kinds[] = {
      {"short lines", "y\r\n"},
      {"plain text", "The quick brown fox jumps over the lazy dog, again and again and again.\r\n"},
      {"colours", "\x1b[1;32mnexo\x1b[0m \x1b[38;2;10;20;30mfile\x1b[m \x1b[44m12\x1b[49m \x1b[3mit\x1b[23m\r\n"},
      {"Polish and Japanese", "zażółć gęślą jaźń 日本語のテキスト zażółć gęślą jaźń\r\n"},
  };
  for (const auto &kind : kinds) {
    std::string text;
    while (text.size() < kPart) text += kind.line;
    nexo::vt::Terminal terminal(120, 40, 10000);
    const auto start = std::chrono::steady_clock::now();
    std::size_t done = 0;
    for (; done < kSize; done += text.size()) terminal.write(text);
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    std::printf("%-20s %6.0f MB/s\n", kind.name, static_cast<double>(done) / 1e6 / took.count());
  }
}
