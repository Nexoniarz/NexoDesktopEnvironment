// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Windows that are no larger than the screen has room for.
#pragma once

class N_Window;

namespace nde {

// How high a window can be on the screen with the pointer, beside panels and below a title bar.
int most_height();

// Makes a window that isn't shown yet smaller if the screen has no room for it.
void fit_to_screen(N_Window &window);

// Gives a window of a fixed width the height of what is in it. When the screen has no room for that,
// all but the lowest `foot` pixels scrolls.
void fit_contents(N_Window &window, int height, int foot);

}  // namespace nde
