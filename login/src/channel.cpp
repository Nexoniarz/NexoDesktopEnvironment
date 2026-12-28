// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "channel.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <system_error>

namespace nexo {

void wipe(std::string &secret) noexcept {
  // Through volatile, or the compiler would leave it out as nobody reads it again.
  secret.resize(secret.capacity());
  volatile char *at = secret.data();
  for (std::size_t i = 0; i < secret.size(); ++i) at[i] = 0;
  secret.clear();
}

std::pair<Channel, Channel> Channel::make() {
  std::array<int, 2> fds{};
  if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, fds.data()) != 0) throw std::system_error(errno, std::generic_category(), "socketpair");
  std::pair<Channel, Channel> out{Channel(fds[0]), Channel(fds[1])};
  for (const int fd : fds)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1) throw std::system_error(errno, std::generic_category(), "fcntl");
  return out;
}

void Channel::close() noexcept {
  if (fd_ >= 0) ::close(std::exchange(fd_, -1));
}

bool Channel::send(std::string_view kind, std::string_view text) {
  if (fd_ < 0 || text.size() > kMostText) return false;
  std::string packet;
  packet.reserve(kind.size() + 1 + text.size());  // in one place, which is wiped
  packet.append(kind).append(1, '\n').append(text);
  ssize_t sent = 0;
  do sent = ::send(fd_, packet.data(), packet.size(), MSG_NOSIGNAL);
  while (sent < 0 && errno == EINTR);
  const bool whole = sent == static_cast<ssize_t>(packet.size());
  wipe(packet);
  return whole;
}

std::optional<Message> Channel::receive() {
  if (fd_ < 0) return std::nullopt;
  std::string packet(kMostText + 64, '\0');  // with room for the kind
  iovec part{packet.data(), packet.size()};
  msghdr header{};
  header.msg_iov = &part;
  header.msg_iovlen = 1;
  ssize_t got = 0;
  do got = recvmsg(fd_, &header, 0);
  while (got < 0 && errno == EINTR);
  std::optional<Message> out;
  if (got > 0 && (header.msg_flags & MSG_TRUNC) == 0) {
    const std::string_view whole(packet.data(), static_cast<std::size_t>(got));
    if (const auto end = whole.find('\n'); end != std::string_view::npos && end > 0)
      out.emplace(std::string(whole.substr(0, end)), std::string(whole.substr(end + 1)));
  }
  wipe(packet);
  return out;
}

}  // namespace nexo
