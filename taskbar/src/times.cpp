// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "times.hpp"

#include <langinfo.h>

#include <array>
#include <string_view>

namespace nde {

std::string format_time(const char *format, const std::tm &time) {
  std::array<char, 128> text{};
  // Not a literal, as each language orders a date its own way. strftime()
  // reads no arguments but the time, so a wrong format can do no harm.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  return {text.data(), std::strftime(text.data(), text.size(), format, &time)};
#pragma GCC diagnostic pop
}

bool twelve_hours() {
  const std::string_view format = nl_langinfo(T_FMT);
  return format.find("%I") != std::string_view::npos ||
         format.find("%r") != std::string_view::npos ||
         format.find("%p") != std::string_view::npos;
}

}  // namespace nde
