// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What other programs can ask of this one on the bus: to show folders and
// files, as browsers do after a download (org.freedesktop.FileManager1).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "dbus.hpp"

namespace nexo {

class Shared;

class Service {
 public:
  explicit Service(Shared &shared);

  // Asks a program that is running to open these in tabs; false if there is none.
  static bool ask_other(const std::vector<std::string> &addresses);

 private:
  bool heard(DBusMessage *message);

  Shared &shared_;
  std::unique_ptr<nde::DBus> bus_;  // nullptr without a bus
};

}  // namespace nexo
