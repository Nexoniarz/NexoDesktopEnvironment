// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What timedatectl, lpstat, powerprofilesctl and nexowm print, in English.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nexo {

std::vector<std::string> lines_of(const std::string &text);

struct ClockAnswer {
  std::string zone;
  bool by_network = false, can_network = false, exact = false;
};
ClockAnswer read_clock(const std::string &text);  // of "timedatectl show"

// "2026-12-28 9:05" as timedatectl takes it; nullopt if there is no such time.
std::optional<std::string> read_time(const std::string &typed);

struct Printer {
  enum class State { Ready, Printing, Stopped } state = State::Ready;
  std::string name;
};
struct PrinterAnswer {
  std::vector<Printer> printers;
  std::string usual;  // where things go when nobody chooses
  std::vector<std::pair<std::string, std::string>> jobs;  // the number, and whose it is
};
PrinterAnswer read_printers(const std::string &text);  // of "lpstat -p -d -o"

struct ProfileAnswer {
  std::vector<std::string> names;
  std::string now;
};
ProfileAnswer read_profiles(const std::string &text);  // of "powerprofilesctl list"

using KeyLines = std::vector<std::pair<std::string, std::string>>;  // keys, action
KeyLines read_keys(const std::string &text);  // of "nexowm --print-keys", or [keys] of its settings
KeyLines keys_section(const std::string &text);

}  // namespace nexo
