// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <string>

namespace nexo {

// The words of the desktop's settings file that the login screen understands,
// and no others: "dark violet round blue waves fill yes", for theme, accent,
// corners, ground, pattern, how a picture fits, and whether it is blurred.
std::string look_of_settings(const std::string &text);

// The same from such words, which somebody else has sent: wrong ones become the usual ones.
std::string look_of_words(const std::string &words);

// The picture behind the time and the password: a file, or "" for the pattern.
std::string picture_of_settings(const std::string &text);

// The settings as the login screen may show them: everybody sees it, so some want nothing of theirs there.
std::string settings_for_login(const std::string &text);

}  // namespace nexo
