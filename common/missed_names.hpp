// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where nexo-notify tells the taskbar about notifications nobody has seen.
//
// Not at org.freedesktop.Notifications: sandboxed programs may send notifications
// there, and must not read those of others. It is even another connection, as
// Flatpak's filter lets a program talk to all names of a connection or to none.
//
//   List() -> a(ussssxb)  id, program, .desktop file without its ending, title,
//                         text, seconds since 1970, waiting; the newest first
//   Open(u id, u time) -> b  goes to the program; false if it has no window
//   Forget(u id), Clear()
//   signal Changed()
#pragma once

namespace nde {

constexpr const char *kMissedService = "org.nexodesktop.Notifications";  // and its interface
constexpr const char *kMissedPath = "/org/nexodesktop/Notifications";
constexpr const char *kMissedEntry = "(ussssxb)";

}  // namespace nde
