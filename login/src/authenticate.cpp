// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "authenticate.hpp"

#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <span>
#include <system_error>

namespace nexo {

namespace {

// PAM frees the answers with free().
char *copy_for_pam(const std::string &text) {
  auto *out = static_cast<char *>(std::malloc(text.size() + 1));
  if (out) std::memcpy(out, text.c_str(), text.size() + 1);
  return out;
}

void drop(std::span<pam_response> answers) {
  for (pam_response &answer : answers) {
    if (!answer.resp) continue;
    volatile char *at = answer.resp;
    while (*at) *at++ = 0;
    std::free(answer.resp);
    answer.resp = nullptr;
  }
}

}  // namespace

Pam::Pam(Channel &channel, const std::string &service, const std::string &user, const std::string &terminal)
    : channel_(channel), conversation_{converse, this} {
  if (pam_start(service.c_str(), user.c_str(), &conversation_, &handle_) != PAM_SUCCESS) {
    handle_ = nullptr;
    return;
  }
  check(pam_set_item(handle_, PAM_TTY, terminal.c_str()));
}

Pam::~Pam() {
  if (handle_) pam_end(handle_, last_);
}

int Pam::check(int result) { return last_ = result; }

int Pam::converse(int count, const pam_message **messages, pam_response **answers, void *data) {
  auto *self = static_cast<Pam *>(data);
  if (count <= 0 || count > PAM_MAX_NUM_MSG || !messages || !answers) return PAM_CONV_ERR;
  auto *out = static_cast<pam_response *>(std::calloc(static_cast<std::size_t>(count), sizeof(pam_response)));
  if (!out) return PAM_BUF_ERR;
  const std::span all(out, static_cast<std::size_t>(count));
  const auto fail = [&] {
    drop(all);
    std::free(out);
    return PAM_CONV_ERR;
  };
  for (int i = 0; i < count; ++i) {
    const pam_message &message = *messages[i];
    const char *text = message.msg ? message.msg : "";
    std::string_view kind;
    switch (message.msg_style) {
      case PAM_PROMPT_ECHO_OFF: kind = kAskSecret; break;
      case PAM_PROMPT_ECHO_ON: kind = kAskPlain; break;
      case PAM_ERROR_MSG: kind = kError; break;
      case PAM_TEXT_INFO: kind = kInfo; break;
      default: return fail();
    }
    if (!self->channel_.send(kind, text)) return fail();
    if (kind == kError || kind == kInfo) continue;
    const auto answer = self->channel_.receive();
    if (!answer || answer->kind != kAnswer || answer->text.size() >= PAM_MAX_RESP_SIZE || answer->text.find('\0') != std::string::npos) {
      self->cancelled_ = true;
      return fail();
    }
    all[static_cast<std::size_t>(i)].resp = copy_for_pam(answer->text);
    if (!all[static_cast<std::size_t>(i)].resp) return fail();
  }
  *answers = out;
  return PAM_SUCCESS;
}

bool Pam::allow() {
  if (!handle_) return false;
  const int account = check(pam_acct_mgmt(handle_, 0));
  if (account == PAM_NEW_AUTHTOK_REQD) return check(pam_chauthtok(handle_, PAM_CHANGE_EXPIRED_AUTHTOK)) == PAM_SUCCESS;
  return account == PAM_SUCCESS;
}

bool Pam::authenticate() { return handle_ && last_ == PAM_SUCCESS && check(pam_authenticate(handle_, 0)) == PAM_SUCCESS; }

std::string Pam::user() const {
  const void *name = nullptr;
  if (!handle_ || pam_get_item(handle_, PAM_USER, &name) != PAM_SUCCESS || !name) return {};
  return static_cast<const char *>(name);
}

bool Pam::set(const std::string &name, const std::string &value) {
  return check(pam_putenv(handle_, (name + "=" + value).c_str())) == PAM_SUCCESS;
}

bool has_service(const std::string &service) {
  // Where Linux-PAM and OpenPAM look.
  for (const char *folder : {"/etc/pam.d", "/usr/lib/pam.d", "/usr/local/etc/pam.d"}) {
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::path(folder) / service, error)) return true;
  }
  return false;
}

}  // namespace nexo
