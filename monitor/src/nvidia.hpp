// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// NVIDIA's cards, whose own driver tells about them only through its library
// (NVML). It is looked for when the program runs, and nothing of it is in here.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sampler.hpp"

namespace nexo {

class Nvidia {
 public:
  Nvidia();
  ~Nvidia();
  Nvidia(const Nvidia &) = delete;
  Nvidia &operator=(const Nvidia &) = delete;

  // Fills in the card with this address on the bus, and what the processes used of it.
  bool read(Card &card, std::vector<Process> &processes);

 private:
  struct Library;
  std::unique_ptr<Library> library_;
  std::map<std::string, unsigned long long> last_;  // the time of the last figures, by card
};

}  // namespace nexo
