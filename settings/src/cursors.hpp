// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The mouse pointer for programs that ask Xcursor: nearly all but those with GTK.
// They find it in the X resources, which are on the root window.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace nde {

// X resources, one in each line: "name:\tvalue". nullopt takes it out.
std::optional<std::string> resource(const std::string &text, const std::string &name);
std::string with_resource(const std::string &text, const std::string &name, const std::optional<std::string> &value);

class Cursors {
 public:
  Cursors() = default;
  ~Cursors() { set("", 0); }  // as it was before
  Cursors(const Cursors &) = delete;
  Cursors &operator=(const Cursors &) = delete;

  void set(const std::string &theme, std::uint32_t size);  // "" and 0: as it was before

 private:
  struct Line {
    const char *name;
    std::optional<std::string> ours, before;
  };
  Line theme_{"Xcursor.theme", {}, {}}, size_{"Xcursor.size", {}, {}};
};

}  // namespace nde
