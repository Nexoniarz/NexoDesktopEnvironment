// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What was copied: the same in some formats, for programs to choose from.
#pragma once

#include <xcb/xcb.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace nde {

struct Item {
  xcb_atom_t target = XCB_ATOM_NONE, type = XCB_ATOM_NONE;
  std::uint8_t format = 8;
  std::vector<std::uint8_t> bytes;
  bool operator==(const Item &) const = default;
};
using Items = std::vector<std::shared_ptr<const Item>>;

}  // namespace nde
