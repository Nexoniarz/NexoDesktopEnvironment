// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Small helpers for texts on the screen.
#pragma once

#include <string>

namespace nde {

// The text, or as much of it as fits, in the font in use.
std::string shortened(const std::string &text, int width);
// The same without its start: of a long way to a folder, the end says more.
std::string shortened_in_front(const std::string &text, int width);

// Names from outside may have any bytes; only what can be shown.
std::string printable(const std::string &text);

// A translated text with one number in it.
std::string format(const char *text, int number);

// The same with one text, for "%s".
std::string format(const char *text, const std::string &word);

// For N_Menu_::add(), where "/" would open another menu and "&" underline a letter.
std::string for_menu(const std::string &text);

// For searching: finds "zol" in "Żółty", as people type names as they come.
std::string plain(const std::string &text);

}  // namespace nde
