// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where nexo-clipboard tells its window about what was copied. Texts people copy are
// private: this is a name of its own, which sandboxed programs don't get at.
//
//   List() -> a(usxs)       id, kind (text, files, picture), seconds since it was
//                           copied, the start of the text; the newest first
//   Picture(u id) -> ay     the PNG file; empty if there is none
//   Choose(u id, u time) -> b   puts it on the clipboard again
//   ChooseLocations(u id, u time) -> b   where the files of it are, as text
//   Forget(u id), Clear()
//   signal Changed()
#pragma once

namespace nde {

constexpr const char *kHistoryService = "org.nexodesktop.Clipboard";  // and its interface
constexpr const char *kHistoryPath = "/org/nexodesktop/Clipboard";
constexpr const char *kHistoryEntry = "(usxs)";
constexpr const char *kKindText = "text", *kKindFiles = "files", *kKindPicture = "picture";

}  // namespace nde
