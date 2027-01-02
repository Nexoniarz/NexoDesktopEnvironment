// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "fake_input.hpp"

#include <xcb/xtest.h>

#include <algorithm>
#include <vector>

#include "key_codes.hpp"

namespace nde {

FakeInput::FakeInput() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *there = xcb_get_extension_data(x_.conn(), &xcb_test_id);
  works_ = there && there->present;
}

void FakeInput::send(std::uint8_t type, std::uint8_t detail, int x, int y) {
  if (!works_) return;
  xcb_test_fake_input(x_.conn(), type, detail, XCB_CURRENT_TIME, XCB_WINDOW_NONE, static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), 0);
  xcb_flush(x_.conn());
}

void FakeInput::move(int x, int y) {
  constexpr std::uint8_t kFromThere = 1;
  send(XCB_MOTION_NOTIFY, kFromThere, x, y);
}

void FakeInput::button(int number, bool down) { send(down ? XCB_BUTTON_PRESS : XCB_BUTTON_RELEASE, static_cast<std::uint8_t>(number)); }

void FakeInput::code(std::uint8_t keycode, bool down) { send(down ? XCB_KEY_PRESS : XCB_KEY_RELEASE, keycode); }

void FakeInput::keys(const std::string &combination, bool down) {
  std::vector<std::uint8_t> codes = codes_of(combination);
  if (!down) std::ranges::reverse(codes);
  for (const std::uint8_t one : codes) code(one, down);
}

}  // namespace nde
