// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Ends the event loop on SIGINT, SIGTERM and SIGHUP.
#pragma once

class N_Window;

namespace nde {

// `quit` is called from the event loop, not from the signal handler. False
// if the system refused.
bool on_quit_signals(void (*quit)());
bool asked_to_quit();

// Waits until the user is done with a window that asks something. Returns early when the
// program is to end. Loops that only wait for the window would keep the program.
void run_dialog(N_Window &window);

}  // namespace nde
