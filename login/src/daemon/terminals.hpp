// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The virtual terminals (Ctrl+Alt+F7 and so on), as Linux and FreeBSD have them.
#pragma once

#include <optional>

namespace nexo {

// The one on the screen; nullopt where there are none, or we may not know.
std::optional<int> shown_terminal();
// Whether some program has it open. False as well where nobody can say.
bool terminal_in_use(int number);
bool show_terminal(int number);

}  // namespace nexo
