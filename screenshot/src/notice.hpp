// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Tells where the picture is; a click on that opens it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

#include "dbus.hpp"

namespace nde {

class Notice {
 public:
  explicit Notice(const std::filesystem::path &file);

 private:
  void send();
  bool hear(DBusMessage *message);

  const std::filesystem::path file_;
  std::optional<dbus_uint32_t> id_;
  std::unique_ptr<DBus> bus_;
};

}  // namespace nde
