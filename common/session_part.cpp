// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "session_part.hpp"

#include <NTK/Ntk.H>

#include <chrono>
#include <cstdlib>

#include "alive.hpp"
#include "i18n.hpp"
#include "notify.hpp"

namespace nde {

namespace {

void on_time(void *data) {
  auto *sign = static_cast<SignOfLife *>(data);
  sign->give();
  if (sign->wanted()) Ntk::repeat_timeout(std::chrono::duration<double>(kAliveEvery).count(), on_time, data);
}

void on_hung_before(void *data) {
  notify(_("A part of the desktop hung and was started again"), static_cast<const char *>(data), "dialog-warning");
}

}  // namespace

void be_a_part_of_the_session(const char *name) {
  static SignOfLife sign;  // as long as the program
  if (sign.wanted()) Ntk::add_timeout(0, on_time, &sign);
  if (!std::getenv(kHungBefore)) return;
  unsetenv(kHungBefore);
  constexpr double kLater = 1;  // it may be nexo-notify itself
  Ntk::add_timeout(kLater, on_hung_before, const_cast<char *>(name));  // only read there
}

}  // namespace nde
