// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Runs a program in the terminal without a window: vt-host COLUMNS ROWS COMMAND...
// For esctest and other tests of terminals.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "child.hpp"
#include "vt/terminal.hpp"

int main(int argc, char **argv) {
  constexpr int kLeast = 4, kUsageError = 2;
  if (argc < kLeast) {
    std::fputs("usage: vt-host COLUMNS ROWS COMMAND...\n", stderr);
    return kUsageError;
  }
  const int columns = static_cast<int>(std::strtol(argv[1], nullptr, 10));
  const int rows = static_cast<int>(std::strtol(argv[2], nullptr, 10));
  nexo::vt::Terminal terminal(columns, rows, 1000);
  terminal.allow_reading();
  std::atomic<nexo::Child *> to = nullptr;
  std::atomic<bool> ended = false;
  nexo::Child child({.words = {argv + 3, argv + argc}}, "", {.columns = terminal.columns(), .rows = terminal.rows()},
                    [&](std::string_view bytes) {
                      to.wait(nullptr);
                      terminal.write(bytes);
                      terminal.show_anyway();
                      to.load()->send(terminal.take_reply());
                    },
                    [&] {
                      ended = true;
                      ended.notify_all();
                    });
  to = &child;
  to.notify_all();
  ended.wait(false);
}
