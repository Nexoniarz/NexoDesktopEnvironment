// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

namespace nde {

// For the programs that nexo-session keeps running: from now on the event loop
// tells it that they aren't stuck (alive.hpp). If this one was started again
// because it was, the user gets to know.
void be_a_part_of_the_session(const char *name);

}  // namespace nde
