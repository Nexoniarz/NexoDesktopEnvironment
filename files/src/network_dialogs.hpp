// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <optional>

#include "connection.hpp"

namespace nexo {

std::optional<NetworkDrive> ask_network_drive();  // a new one; nullopt: never mind

Questions network_questions(const std::string &name);  // for the drive with this name

}  // namespace nexo
