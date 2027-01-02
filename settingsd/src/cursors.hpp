// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The mouse pointer for programs that ask Xcursor: nearly all but those with GTK.
// They find it in the X resources, which are on the root window.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace nde {

std::string read_resources();  // all of the X resources

class Cursors {
 public:
  Cursors() = default;
  ~Cursors() { set("", 0); }  // as it was before
  Cursors(const Cursors &) = delete;
  Cursors &operator=(const Cursors &) = delete;

  void set(const std::string &theme, std::uint32_t size);  // "" and 0: as it was before

 private:
  static void renew(const std::string &resources);
  struct Line {
    const char *name;
    std::optional<std::string> ours, before;
  };
  Line theme_{"Xcursor.theme", {}, {}}, size_{"Xcursor.size", {}, {}};
};

}  // namespace nde
