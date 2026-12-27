// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// Disks and sticks that the user can mount, through UDisks. Without it there
// are none.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nde {

struct Drive {
  std::string id;     // the object of its file system
  std::string name;   // empty when it has none; then the size says more
  std::string model;  // of the hardware, such as "WDC WD10EALS"; may be empty
  std::uint64_t size = 0;
  std::string place;  // where it is mounted, or empty
  bool removable = false;
};

class Drives {
 public:
  explicit Drives(std::function<void()> changed);

  std::vector<Drive> all() const;  // by name
  // `done` gets where it is now, or nothing if it didn't work.
  void mount(const std::string &id, std::function<void(const std::string &place)> done);
  void unmount(const std::string &id, std::function<void(bool worked)> done);

 private:
  std::function<void()> changed_;
  ObjectTree tree_;
};

}  // namespace nde
