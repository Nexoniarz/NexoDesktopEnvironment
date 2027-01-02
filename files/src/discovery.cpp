// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "discovery.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <optional>
#include <random>
#include <string_view>
#include <utility>

namespace nexo {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t kMostAnswer = 64 * 1024;  // a UDP packet can't be larger, and no list of facts should
constexpr std::size_t kMostComputers = 200;
constexpr auto kWebPatience = std::chrono::milliseconds(1000);  // for each computer to say its name

class Socket {
 public:
  explicit Socket(int type) : fd_(socket(AF_INET, type, 0)) {
    if (fd_ < 0) return;
    // Not all systems have the flags for socket() itself.
    if (fcntl(fd_, F_SETFD, FD_CLOEXEC) != 0 || fcntl(fd_, F_SETFL, O_NONBLOCK) != 0) close(std::exchange(fd_, -1));
  }
  ~Socket() {
    if (fd_ >= 0) close(fd_);
  }
  Socket(const Socket &) = delete;
  Socket &operator=(const Socket &) = delete;
  int get() const { return fd_; }
  bool ok() const { return fd_ >= 0; }

 private:
  int fd_;
};

sockaddr_in address_of(in_addr ip, std::uint16_t port) {
  sockaddr_in out{};
  out.sin_family = AF_INET;
  out.sin_port = htons(port);
  out.sin_addr = ip;
  return out;
}

// False when the time is over, or it is to stop.
bool wait_for(int fd, short what, Clock::time_point until, const std::atomic<bool> &stop) {
  while (!stop) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
    if (left <= 0) return false;
    constexpr long long kLookUp = 100;  // whether it is to stop
    pollfd wait{fd, what, 0};
    const int ready = poll(&wait, 1, static_cast<int>(std::min<long long>(left, kLookUp)));
    if (ready > 0) return true;
    if (ready < 0 && errno != EINTR) return false;
  }
  return false;
}

std::string new_id() {
  std::random_device source;  // not a secret, only another one each time
  std::array<char, 48> text{};
  const auto part = [&source] { return static_cast<unsigned>(source()); };
  std::snprintf(text.data(), text.size(), "%08x-%04x-4%03x-a%03x-%08x%04x", part(), part() & 0xffffU, part() & 0xfffU,
                part() & 0xfffU, part(), part() & 0xffffU);
  return text.data();
}

std::string envelope(const std::string &to, const std::string &action, const std::string &more, const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
         "<soap:Envelope xmlns:soap=\"http://www.w3.org/2003/05/soap-envelope\""
         " xmlns:wsa=\"http://schemas.xmlsoap.org/ws/2004/08/addressing\""
         " xmlns:wsd=\"http://schemas.xmlsoap.org/ws/2005/04/discovery\""
         " xmlns:wsdp=\"http://schemas.xmlsoap.org/ws/2006/02/devprof\">"
         "<soap:Header><wsa:To>" + to + "</wsa:To><wsa:Action>" + action + "</wsa:Action><wsa:MessageID>urn:uuid:" +
         new_id() + "</wsa:MessageID>" + more + "</soap:Header><soap:Body>" + body + "</soap:Body></soap:Envelope>";
}

// What is in the first element with this name, whatever short form its
// namespace has: "<x:Name a="b">this</x:Name>".
std::string_view inside(std::string_view text, std::string_view name) {
  for (std::size_t at = text.find('<'); at != std::string_view::npos; at = text.find('<', at + 1)) {
    const std::size_t end = text.find('>', at);
    if (end == std::string_view::npos) return {};
    std::string_view tag = text.substr(at + 1, end - at - 1);
    if (tag.starts_with('/') || tag.ends_with('/')) continue;
    tag = tag.substr(0, tag.find_first_of(" \t\r\n"));
    const std::string whole(tag);  // as it closes
    if (const std::size_t colon = tag.find(':'); colon != std::string_view::npos) tag.remove_prefix(colon + 1);
    if (tag != name) continue;
    const std::size_t close = text.find("</" + whole + ">", end);
    return close == std::string_view::npos ? std::string_view() : text.substr(end + 1, close - end - 1);
  }
  return {};
}

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r\n";
  const std::size_t from = text.find_first_not_of(kSpace);
  if (from == std::string_view::npos) return {};
  return text.substr(from, text.find_last_not_of(kSpace) - from + 1);
}

// Asks the computer's own web server, which has to say what it is.
std::string ask_name(const std::string &ip, const Match &match, const std::atomic<bool> &stop) {
  const Socket web(SOCK_STREAM);
  in_addr where{};
  if (!web.ok() || inet_pton(AF_INET, ip.c_str(), &where) != 1) return {};
  const auto until = Clock::now() + kWebPatience;
  const sockaddr_in address = address_of(where, match.port);
  // The way the socket functions want an address of any kind.
  if (connect(web.get(), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
    if (errno != EINPROGRESS || !wait_for(web.get(), POLLOUT, until, stop)) return {};
    int error = 0;
    socklen_t size = sizeof(error);
    if (getsockopt(web.get(), SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error != 0) return {};
  }
  const std::string question =
      envelope(match.id, "http://schemas.xmlsoap.org/ws/2004/09/transfer/Get",
               "<wsa:ReplyTo><wsa:Address>http://schemas.xmlsoap.org/ws/2004/08/addressing/role/anonymous</wsa:Address></wsa:ReplyTo>"
               "<wsa:From><wsa:Address>urn:uuid:" + new_id() + "</wsa:Address></wsa:From>", "");
  // 1.0: then the answer comes in one part, and the connection ends with it.
  std::string request = "POST " + match.path + " HTTP/1.0\r\nHost: " + ip + ":" + std::to_string(match.port) +
                        "\r\nContent-Type: application/soap+xml\r\nContent-Length: " + std::to_string(question.size()) +
                        "\r\nConnection: close\r\n\r\n" + question;
  while (!request.empty()) {
    if (!wait_for(web.get(), POLLOUT, until, stop)) return {};
    const ssize_t sent = send(web.get(), request.data(), request.size(), MSG_NOSIGNAL);
    if (sent < 0 && errno != EINTR && errno != EAGAIN) return {};
    if (sent > 0) request.erase(0, static_cast<std::size_t>(sent));
  }
  std::string answer;
  std::array<char, 4096> part{};
  while (answer.size() < kMostAnswer && wait_for(web.get(), POLLIN, until, stop)) {
    const ssize_t got = recv(web.get(), part.data(), part.size(), 0);
    if (got == 0) break;
    if (got < 0 && errno != EINTR && errno != EAGAIN) break;
    if (got > 0) answer.append(part.data(), static_cast<std::size_t>(got));
  }
  return read_computer_name(answer);
}

// One socket for each network we are in, as a packet to a group goes to one only.
std::vector<in_addr> own_networks() {
  std::vector<in_addr> out;
  ifaddrs *all = nullptr;
  if (getifaddrs(&all) != 0) return out;
  for (const ifaddrs *one = all; one; one = one->ifa_next) {
    if (!one->ifa_addr || one->ifa_addr->sa_family != AF_INET) continue;
    constexpr unsigned kWanted = IFF_UP | IFF_MULTICAST;
    if ((one->ifa_flags & kWanted) != kWanted || (one->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)) != 0) continue;
    // Its family says that it is one.
    out.push_back(reinterpret_cast<const sockaddr_in *>(one->ifa_addr)->sin_addr);
  }
  freeifaddrs(all);
  return out;
}

}  // namespace

Match read_match(const std::string &text, const std::string &sender) {
  const std::string_view match = inside(text, "ProbeMatch");
  Match out;
  const std::string_view id = trimmed(inside(match, "Address"));
  constexpr std::size_t kMostId = 200;
  constexpr std::string_view kNotInXml = "<>&\"'";  // it goes into our question as it is
  if (id.empty() || id.size() > kMostId || id.find_first_of(kNotInXml) != std::string_view::npos) return out;
  std::string_view addresses = inside(match, "XAddrs");
  while (!(addresses = trimmed(addresses)).empty()) {
    const std::string_view one = addresses.substr(0, addresses.find_first_of(" \t\r\n"));
    addresses.remove_prefix(one.size());
    const std::string start = "http://" + sender + ":";
    if (!one.starts_with(start)) continue;
    const std::string_view rest = one.substr(start.size());
    const std::size_t slash = rest.find('/');
    const std::string_view port = rest.substr(0, slash);
    const std::string_view path = slash == std::string_view::npos ? "/" : rest.substr(slash);
    const auto [end, error] = std::from_chars(port.data(), port.data() + port.size(), out.port);
    if (error != std::errc() || end != port.data() + port.size() || out.port == 0) continue;
    if (std::ranges::any_of(path, [](char c) { return c <= ' ' || c > '~'; })) continue;
    out.id = id;
    out.path = path;
    return out;
  }
  return {};
}

// "<pub:Computer>OFFICE-PC/Workgroup:WORKGROUP</pub:Computer>", also with "\Domain:"
std::string read_computer_name(const std::string &text) {
  std::string_view name = trimmed(inside(text, "Computer"));
  name = name.substr(0, name.find_first_of("/\\"));
  constexpr std::size_t kMost = 63;  // of a name in the network
  const bool good = !name.empty() && name.size() <= kMost && std::ranges::none_of(name, [](char c) {
    return static_cast<unsigned char>(c) <= ' ' || c == '<' || c == '&' || c == '\x7f';
  });
  return good ? std::string(name) : std::string();
}

std::vector<Computer> find_computers(const std::atomic<bool> &stop, const Searching &where) {
  const Socket search(SOCK_DGRAM);
  in_addr group{};
  if (!search.ok() || inet_pton(AF_INET, where.group.c_str(), &group) != 1) return {};
  const std::string question =
      envelope("urn:schemas-xmlsoap-org:ws:2005:04:discovery", "http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe", "",
               "<wsd:Probe><wsd:Types>wsdp:Device</wsd:Types></wsd:Probe>");
  const sockaddr_in to = address_of(group, where.port);
  const auto ask = [&] {
    return sendto(search.get(), question.data(), question.size(), 0, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) >= 0;
  };
  bool asked = false;
  if (IN_MULTICAST(ntohl(group.s_addr))) {
    for (const in_addr &network : own_networks())
      if (setsockopt(search.get(), IPPROTO_IP, IP_MULTICAST_IF, &network, sizeof(network)) == 0) asked = ask() || asked;
  } else {
    asked = ask();
  }
  if (!asked) return {};
  std::vector<std::pair<std::string, Match>> found;
  const auto until = Clock::now() + where.patience;
  std::string packet;
  while (found.size() < kMostComputers && wait_for(search.get(), POLLIN, until, stop)) {
    packet.resize(kMostAnswer);
    sockaddr_in from{};
    socklen_t size = sizeof(from);
    const ssize_t got = recvfrom(search.get(), packet.data(), packet.size(), 0, reinterpret_cast<sockaddr *>(&from), &size);
    if (got <= 0) continue;
    packet.resize(static_cast<std::size_t>(got));
    std::array<char, INET_ADDRSTRLEN> ip{};
    if (!inet_ntop(AF_INET, &from.sin_addr, ip.data(), ip.size())) continue;
    Match match = read_match(packet, ip.data());
    // It may answer more than once.
    if (!match.id.empty() && std::ranges::none_of(found, [&](const auto &f) { return f.second.id == match.id; }))
      found.emplace_back(ip.data(), std::move(match));
  }
  std::vector<Computer> out;
  for (const auto &[ip, match] : found) {  // printers and such answer too, but are no computers
    if (stop) break;
    Computer computer{ip, ask_name(ip, match, stop)};
    if (!computer.name.empty() && std::ranges::find(out, computer) == out.end()) out.push_back(std::move(computer));
  }
  return out;
}

}  // namespace nexo
