// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Ends the event loop on SIGINT, SIGTERM and SIGHUP.
#pragma once

namespace nde {

// `quit` is called from the event loop, not from the signal handler. False
// if the system refused.
bool on_quit_signals(void (*quit)());

}  // namespace nde
