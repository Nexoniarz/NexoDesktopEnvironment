// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

namespace nde {

// Where sessions reach nexo-login, to let somebody else log in beside them.
// Missing when another login manager has started them.
constexpr const char *kLoginDoor = "/run/nexo-login/door";

}  // namespace nde
