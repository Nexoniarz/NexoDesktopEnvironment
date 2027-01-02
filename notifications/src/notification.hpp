// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace nde {

enum class Urgency : std::uint8_t { Low = 0, Normal = 1, Critical = 2 };

// Why a notification went away, as NotificationClosed tells it.
enum class CloseReason : std::uint32_t { Expired = 1, Dismissed = 2, Closed = 3, Undefined = 4 };

// A picture sent over the bus, checked: `pixels` holds height * width * channels.
struct Picture {
  int width = 0;
  int height = 0;
  int channels = 0;
  std::vector<std::uint8_t> pixels;
};

struct Action {
  std::string key;
  std::string label;
};

struct Notification {
  std::uint32_t id = 0;
  std::string app_name;
  std::string title;
  std::string body;
  std::string icon;           // a name from the icon theme, or a file
  std::string desktop_entry;  // the program's .desktop file, without the ending
  Picture picture;
  std::vector<Action> actions;  // without the default one
  bool has_default = false;     // the program handles a click itself
  bool resident = false;        // stays after an action
  bool silent = false;          // the program makes a sound itself, or wants none
  bool transient = false;       // not worth keeping, the program says
  Urgency urgency = Urgency::Normal;
  int timeout_ms = -1;          // -1: ours to choose, 0: never
  std::uint32_t sender_pid = 0;  // 0: unknown
  std::int64_t when = 0;         // it came, in seconds since 1970
};

}  // namespace nde
