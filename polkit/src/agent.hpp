// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Tells polkit that we ask the user of this session, and does so.
#pragma once

#include <functional>
#include <list>
#include <string>
#include <vector>

#include "dbus.hpp"
#include "question.hpp"

namespace nde {

class Agent {
 public:
  // `lost` when polkit doesn't want us or the bus is gone. Throws std::runtime_error without a bus.
  Agent(std::string session, std::vector<std::string> places, std::function<void()> lost);
  ~Agent();
  Agent(const Agent &) = delete;
  Agent &operator=(const Agent &) = delete;

  void work();  // asks what has come; from the main loop
  void stop();

 private:
  struct Request {
    Message message;
    std::string cookie, text;
    std::vector<std::string> people;
  };
  Message authority_call(const char *method, bool with_language) const;
  void sign_up();
  bool handle(DBusMessage *message);
  void begin(DBusMessage *message);
  void cancel(const std::string &cookie);
  void refuse(DBusMessage *message, const char *name, const char *text);

  const std::string session_;
  const std::vector<std::string> places_;
  std::function<void()> lost_;
  std::string polkit_;  // its unique name: nobody else may ask for passwords
  std::list<Request> waiting_;
  Question *open_ = nullptr;
  DBus bus_;
};

}  // namespace nde
