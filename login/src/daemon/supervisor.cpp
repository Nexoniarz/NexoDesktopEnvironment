// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "supervisor.hpp"

#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "door.hpp"
#include "login_door.hpp"
#include "processes.hpp"
#include "server.hpp"
#include "signals.hpp"
#include "terminals.hpp"

namespace nexo {

namespace {

constexpr std::size_t kMostPlaces = 6;     // from the usual terminal 7 up to 12, the last with a key
constexpr long kMostClientsOfOne = 8;      // a locked screen needs one

std::optional<uid_t> user_id(std::string_view text) {
  uid_t out = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
  return error == std::errc() && end == text.data() + text.size() ? std::optional(out) : std::nullopt;
}

}  // namespace

Supervisor::~Supervisor() {
  // All at once: each may have to wait for programs that take their time.
  for (const Place &place : places_)
    if (place.pid > 0) kill(place.pid, SIGTERM);
  for (Place &place : places_) stop_process(place.pid, kPlacePatience);
  if (door_.open()) unlink(nde::kLoginDoor);
}

void Supervisor::prepare_folders() const {
  const passwd *greeter = getpwnam(config_.greeter_user.c_str());
  if (!greeter || greeter->pw_uid == 0) throw std::runtime_error("there is no user " + config_.greeter_user + " for the login screen");
  const gid_t greeter_group = greeter->pw_gid;
  // Others may pass through it to their own cookie, but not look around.
  constexpr mode_t kPass = 0711, kPrivate = 0700, kGroup = 0750;
  const auto make = [](const std::filesystem::path &folder, mode_t mode, gid_t group) {
    std::filesystem::create_directories(folder);
    if (chown(folder.c_str(), 0, group) != 0 || chmod(folder.c_str(), mode) != 0)
      throw std::system_error(errno, std::generic_category(), folder.string());
  };
  make(config_.run_folder, kPass, 0);
  make(config_.run_folder / "faces", kGroup, greeter_group);
  make(config_.state_folder, kPrivate, 0);
}

void Supervisor::run() {
  prepare_folders();
  const std::filesystem::path door = nde::kLoginDoor;
  if (door.parent_path() == config_.run_folder) door_ = open_door(door);
  else log_line("sessions can't find us in " + config_.run_folder.string() + ", so only one user can be logged in");
  open_place(!config_.auto_login.empty());
  while (true) {
    std::vector<pollfd> fds;
    for (const Place &place : places_) fds.push_back({place.channel.fd(), POLLIN, 0});
    for (const Client &client : clients_) fds.push_back({client.channel.fd(), POLLIN, 0});
    fds.push_back({door_.fd(), POLLIN, 0});  // poll() passes over -1
    wait_for(fds);
    const std::size_t places = places_.size();
    // From the end, as those that are gone are taken out.
    for (std::size_t i = clients_.size(); i-- > 0;)
      if (fds[places + i].revents != 0 && !hear_client(clients_[i])) clients_.erase(clients_.begin() + static_cast<std::ptrdiff_t>(i));
    for (std::size_t i = 0; i < places; ++i)
      if (fds[i].revents != 0) hear_place(i);
    if (fds.back().revents != 0) take_client();
    reap();
  }
}

// Not faster than somebody can see what is wrong, and not without end.
void Supervisor::slow_down(PlaceEnd how) {
  using Clock = std::chrono::steady_clock;
  constexpr std::size_t kMost = 6;
  constexpr auto kWithin = std::chrono::seconds(30);
  const auto now = Clock::now();
  rounds_.push_back(now);
  while (now - rounds_.front() > kWithin) rounds_.pop_front();
  if (rounds_.size() >= kMost) throw std::runtime_error("the login screen doesn't stay up");
  // When the computer starts, we may be faster than the driver of its graphics card: longer each time.
  constexpr auto kPause = std::chrono::milliseconds(500);
  if (how == PlaceEnd::NoServer) rest(kPause * rounds_.size());
}

std::optional<int> Supervisor::free_terminal() const {
  if (places_.size() >= kMostPlaces) return std::nullopt;
  // The first one is ours, whoever has written something there.
  if (config_.terminal <= 0 || places_.empty()) return config_.terminal;
  for (int number = config_.terminal; number < config_.terminal + static_cast<int>(kMostPlaces); ++number)
    if (std::ranges::find(places_, number, &Place::terminal) == places_.end() && !terminal_in_use(number)) return number;
  return std::nullopt;
}

bool Supervisor::open_place(bool automatic) {
  const std::optional<int> terminal = free_terminal();
  if (!terminal) {
    log_line("there is no free terminal for another login screen");
    return false;
  }
  auto [ours, theirs] = Channel::make();
  std::fflush(nullptr);
  const pid_t child = fork_plain();
  if (child < 0) throw std::system_error(errno, std::generic_category(), "fork");
  if (child == 0) {
    PlaceEnd end = PlaceEnd::Failed;
    try {
      // What is of the others isn't for this one.
      ours.close();
      door_.close();
      places_.clear();
      clients_.clear();
      install_signals();
      Config config = config_;
      config.terminal = *terminal;
      end = run_place(config, automatic, std::move(theirs));
    } catch (const Quit &) {
      end = PlaceEnd::Unseen;
    } catch (const NoServer &error) {
      log_line(error.what());
      end = PlaceEnd::NoServer;
    } catch (const std::exception &error) {
      log_line(error.what());
    }
    std::fflush(nullptr);
    _exit(static_cast<int>(end));
  }
  automatic_ = automatic;
  places_.push_back({.pid = child, .terminal = *terminal, .channel = std::move(ours), .user = {}});
  return true;
}

void Supervisor::reap() {
  for (std::size_t i = 0; i < places_.size();) {
    int status = 0;
    if (waitpid(places_[i].pid, &status, WNOHANG) != places_[i].pid) {
      ++i;
      continue;
    }
    places_.erase(places_.begin() + static_cast<std::ptrdiff_t>(i));
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : static_cast<int>(PlaceEnd::Failed);
    const bool known = code >= static_cast<int>(PlaceEnd::Seen) && code <= static_cast<int>(PlaceEnd::NoServer);
    place_ended(known ? static_cast<PlaceEnd>(code) : PlaceEnd::Failed);
    i = 0;  // there may be a new one
  }
}

// There is always a login screen, or somebody who is logged in.
void Supervisor::place_ended(PlaceEnd how) {
  if (places_.empty()) {
    slow_down(how);
    open_place(how == PlaceEnd::NoServer && automatic_);  // nobody has come in yet, so that is still to do
    return;
  }
  if (how == PlaceEnd::Seen) {
    if (const Place *screen = login_screen()) return show(*screen);
    if (open_place(false)) return;
  }
  // Nobody is to be left in front of an empty terminal.
  if (std::ranges::none_of(places_, [this](const Place &place) { return is_shown(place); })) show(places_.front());
}

void Supervisor::hear_place(std::size_t index) {
  Place &place = places_[index];
  const auto message = place.channel.receive();
  if (!message) return place.channel.close();  // it has said all it had to; its end is for reap()
  const auto user = message->kind == kIn ? user_id(message->text) : std::nullopt;
  if (!user) return;
  const Place *other = place_of(*user);
  if (!other || other == &place) {
    place.user = user;
    place.channel.send(kBegin);
    return;
  }
  // They have a session, and have just given the password: back to it, and past its lock.
  show(*other);
  for (Client &client : clients_)
    if (client.locked && client.user == *user) client.channel.send(kUnlock);
  place.channel.send(kElsewhere);
}

void Supervisor::take_client() {
  Channel channel = let_in(door_);
  if (!channel.open()) return;
  const auto user = peer_of(channel.fd());
  // Only for people who are logged in here, and none of them can keep the others out.
  if (!user || !place_of(*user) || std::ranges::count(clients_, *user, &Client::user) >= kMostClientsOfOne) return;
  clients_.push_back({.channel = std::move(channel), .user = *user});
}

bool Supervisor::hear_client(Client &client) {
  const auto message = client.channel.receive();
  if (!message) return false;
  if (message->kind == kLocked) client.locked = true;
  if (message->kind == kSwitch && !let_another_in(client.user)) return client.channel.send(kRefused);
  return true;
}

bool Supervisor::let_another_in(uid_t user) {
  const Place *from = place_of(user);
  // Only who sits in front of it: nobody else may take the screen away.
  if (!from || !is_shown(*from)) return false;
  if (const Place *screen = login_screen()) {
    show(*screen);
    return true;
  }
  return open_place(false);  // its X server comes to the front by itself
}

void Supervisor::show(const Place &place) const {
  if (place.terminal > 0 && !show_terminal(place.terminal)) log_line("cannot switch to terminal " + std::to_string(place.terminal));
}

bool Supervisor::is_shown(const Place &place) const {
  const auto shown = shown_terminal();
  return place.terminal <= 0 || !shown || *shown == place.terminal;
}

Supervisor::Place *Supervisor::place_of(uid_t user) {
  const auto it = std::ranges::find(places_, std::optional(user), &Place::user);
  return it == places_.end() ? nullptr : &*it;
}

Supervisor::Place *Supervisor::login_screen() {
  const auto it = std::ranges::find(places_, std::optional<uid_t>(), &Place::user);
  return it == places_.end() ? nullptr : &*it;
}

}  // namespace nexo
