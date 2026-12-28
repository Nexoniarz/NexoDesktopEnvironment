// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// How the parts of the login talk to each other: a pair of sockets that keeps
// messages whole. Each has a kind, and a text that may have anything in it.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace nexo {

// Overwrites it, so that a password doesn't stay in memory.
void wipe(std::string &secret) noexcept;

struct Message {
  std::string kind, text;
  Message() = default;
  Message(std::string k, std::string t) : kind(std::move(k)), text(std::move(t)) {}
  Message(Message &&) = default;
  Message &operator=(Message &&) = default;
  Message(const Message &) = delete;
  Message &operator=(const Message &) = delete;
  ~Message() { wipe(text); }
};

class Channel {
 public:
  static constexpr std::size_t kMostText = 16 * 1024;

  Channel() = default;
  explicit Channel(int fd) : fd_(fd) {}
  ~Channel() { close(); }
  Channel(Channel &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  Channel &operator=(Channel &&other) noexcept {
    if (this != &other) {
      close();
      fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
  }
  Channel(const Channel &) = delete;
  Channel &operator=(const Channel &) = delete;

  // Both ends, closed in programs that are started. Throws std::system_error.
  static std::pair<Channel, Channel> make();

  int fd() const { return fd_; }
  bool open() const { return fd_ >= 0; }
  void close() noexcept;
  // False when the other end is gone, or the text is too long.
  bool send(std::string_view kind, std::string_view text = {});
  // Waits. nullopt: the other end is gone, or says what no message is.
  std::optional<Message> receive();

 private:
  int fd_ = -1;
};

// The kinds. From the side that knows PAM:
constexpr std::string_view kAskSecret = "ask-secret", kAskPlain = "ask", kInfo = "info", kError = "error";
constexpr std::string_view kAccepted = "accepted", kRefused = "refused";
// to it:
constexpr std::string_view kLogin = "login", kAnswer = "answer", kCancel = "cancel", kBegin = "begin";
// and what the greeter gets to show; the parts of a text are separated by kPart.
constexpr std::string_view kUser = "user", kSession = "session", kLast = "last", kReady = "ready";
constexpr char kPart = '\x1f';

}  // namespace nexo
