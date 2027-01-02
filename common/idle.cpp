// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "idle.hpp"

#include <xcb/screensaver.h>

namespace nde {

Idle::Idle() {
  if (!x_.ok()) return;
  const xcb_query_extension_reply_t *there = xcb_get_extension_data(x_.conn(), &xcb_screensaver_id);
  works_ = there && there->present;
}

double Idle::seconds() const {
  if (!works_) return 0;
  const Reply<xcb_screensaver_query_info_reply_t> info(
      xcb_screensaver_query_info_reply(x_.conn(), xcb_screensaver_query_info(x_.conn(), x_.root()), nullptr));
  constexpr double kMs = 1000;
  return info ? info->ms_since_user_input / kMs : 0;
}

}  // namespace nde
