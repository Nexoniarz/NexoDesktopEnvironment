// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "door.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <string>
#include <system_error>

#include "login_door.hpp"

namespace nexo {

namespace {

bool set_flags(int fd, bool wait) {
  return fcntl(fd, F_SETFD, FD_CLOEXEC) != -1 && (wait || fcntl(fd, F_SETFL, O_NONBLOCK) != -1);
}

// nullopt if the name is too long for a socket.
std::optional<sockaddr_un> address_of(std::string_view file) {
  sockaddr_un out{};
  out.sun_family = AF_UNIX;
  if (file.size() >= sizeof(out.sun_path)) return std::nullopt;
  std::ranges::copy(file, out.sun_path);
  return out;
}

const sockaddr *plain(const sockaddr_un &address) { return reinterpret_cast<const sockaddr *>(&address); }  // as the sockets want it

}  // namespace

Channel open_door(const std::filesystem::path &file) {
  const auto fail = [&file] { throw std::system_error(errno, std::generic_category(), file.string()); };
  const auto address = address_of(file.string());
  if (!address) throw std::system_error(ENAMETOOLONG, std::generic_category(), file.string());
  Channel out(socket(AF_UNIX, SOCK_SEQPACKET, 0));
  if (!out.open() || !set_flags(out.fd(), false)) fail();
  if (unlink(file.c_str()) != 0 && errno != ENOENT) fail();  // of one that didn't end in order
  constexpr int kWaiting = 16;
  constexpr mode_t kEverybody = 0666;
  if (bind(out.fd(), plain(*address), sizeof(*address)) != 0 || chmod(file.c_str(), kEverybody) != 0 || listen(out.fd(), kWaiting) != 0) fail();
  return out;
}

Channel let_in(const Channel &door) {
  Channel out(accept(door.fd(), nullptr, nullptr));
  if (out.open() && !set_flags(out.fd(), false)) out.close();
  return out;
}

Channel knock() {
  const auto address = address_of(nde::kLoginDoor);
  Channel out(socket(AF_UNIX, SOCK_SEQPACKET, 0));
  if (!address || !out.open() || !set_flags(out.fd(), true) || connect(out.fd(), plain(*address), sizeof(*address)) != 0 ||
      peer_of(out.fd()) != uid_t{0})
    out.close();
  return out;
}

std::optional<uid_t> peer_of(int fd) {
#ifdef NEXO_HAS_GETPEEREID
  uid_t user = 0;
  gid_t group = 0;
  if (getpeereid(fd, &user, &group) != 0) return std::nullopt;
  return user;
#else
  ucred who{};
  socklen_t size = sizeof(who);
  if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &size) != 0 || size != sizeof(who)) return std::nullopt;
  return who.uid;
#endif
}

}  // namespace nexo
