// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Asks PAM who somebody is; its questions go through a channel to a window.
#pragma once

#include <security/pam_appl.h>

#include <string>

#include "channel.hpp"

namespace nexo {

class Pam {
 public:
  // `terminal` is where it happens, such as "tty7" or ":0".
  Pam(Channel &channel, const std::string &service, const std::string &user, const std::string &terminal);
  ~Pam();
  Pam(const Pam &) = delete;
  Pam &operator=(const Pam &) = delete;

  // Whether it is this user, whom PAM asks for their password or something else.
  bool authenticate();
  // Whether they may come in now. An expired password has to be changed on the
  // way. The locked screen doesn't ask this: who has locked it is in already.
  bool allow();

  std::string user() const;  // PAM may have found another name for them
  bool set(const std::string &name, const std::string &value);  // in the session's environment
  pam_handle_t *get() const { return handle_; }
  int check(int result);  // remembers it for the end, and returns it
  bool cancelled() const { return cancelled_; }

 private:
  static int converse(int count, const pam_message **messages, pam_response **answers, void *self);

  Channel &channel_;
  pam_conv conversation_;
  pam_handle_t *handle_ = nullptr;
  int last_ = PAM_SUCCESS;
  bool cancelled_ = false;
};

// Whether there are rules for this service. Without them PAM refuses everybody.
bool has_service(const std::string &service);

}  // namespace nexo
