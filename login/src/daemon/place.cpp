// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "place.hpp"

#include <pwd.h>
#include <sys/wait.h>

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "people.hpp"
#include "server.hpp"
#include "signals.hpp"
#include "terminals.hpp"
#include "worker.hpp"

namespace nexo {

namespace {

constexpr const char *kService = "nexo-login", *kAutoService = "nexo-login-auto", *kGreeterService = "nexo-login-greeter";

// Whether this child has ended. Its ID is free for others from then on.
bool has_ended(pid_t pid) { return pid > 0 && waitpid(pid, nullptr, WNOHANG) == pid; }

class Place {
 public:
  Place(const Config &config, Channel supervisor) : config_(config), memory_(config.state_folder), supervisor_(std::move(supervisor)) {
    const passwd *greeter = getpwnam(config_.greeter_user.c_str());
    if (!greeter) throw std::runtime_error("there is no user " + config_.greeter_user);
    greeter_id_ = greeter->pw_uid;
    greeter_group_ = greeter->pw_gid;
  }

  // The login screen, until somebody is let in or it ends.
  PlaceEnd log_in() {
    const std::vector<SessionInfo> sessions = find_sessions(config_.session_folders, config_.path);
    std::unique_ptr<Worker> somebody;
    std::string user, session;
    {
      XServer server(config_);
      Greeter greeter = start_greeter(server);
      introduce(greeter.channel, sessions);
      while (session.empty()) {
        if (has_ended(server.pid())) {
          server.ended();
          throw std::runtime_error("the X server of the login screen has ended");
        }
        std::vector<pollfd> fds{{greeter.channel.fd(), POLLIN, 0}};
        if (somebody) fds.push_back({somebody->channel().fd(), POLLIN, 0});
        wait_for(fds);
        if (fds.size() > 1 && fds[1].revents != 0) hear_worker(somebody, greeter.channel, user);
        if (fds[0].revents == 0) continue;
        auto message = greeter.channel.receive();
        if (!message) throw std::runtime_error("the login screen has ended");
        hear_greeter(*message, somebody, user, session, sessions);
      }
    }
    // The login screen and its server are gone here; the session gets its own.
    return run_session(*somebody, user, session, sessions);
  }

  // Without a login screen, for the user of the settings.
  PlaceEnd log_in_automatically() {
    const std::vector<SessionInfo> sessions = find_sessions(config_.session_folders, config_.path);
    Entrance how = entrance(kAutoService, config_.auto_login);
    how.ask = false;
    Worker worker(how);
    const auto answer = worker.channel().receive();
    if (!answer || answer->kind != kAccepted) throw std::runtime_error("PAM doesn't let " + config_.auto_login + " in without a password");
    return run_session(worker, answer->text, session_for(answer->text, sessions), sessions);
  }

 private:
  struct Greeter {
    std::unique_ptr<Worker> worker;
    Channel channel;
  };

  bool is_shown() const {
    const auto shown = shown_terminal();
    return config_.terminal <= 0 || !shown || *shown == config_.terminal;
  }
  std::string terminal() const { return config_.terminal > 0 ? "tty" + std::to_string(config_.terminal) : "console"; }
  Entrance entrance(const char *service, const std::string &user) const {
    return {.service = service, .user = user, .ask = true, .terminal = terminal(), .seat = config_.seat, .greeter = false, .path = config_.path};
  }

  Greeter start_greeter(XServer &server) {
    auto [ours, theirs] = Channel::make();
    Greeter out;
    Entrance how = entrance(kGreeterService, config_.greeter_user);
    how.ask = false;
    how.greeter = true;
    out.worker = std::make_unique<Worker>(how, theirs.fd());
    const auto answer = out.worker->channel().receive();
    if (!answer || answer->kind != kAccepted) throw std::runtime_error("PAM doesn't let " + config_.greeter_user + " show the login screen");
    const Start start{.display = server.display(), .cookie_file = server.cookie_for(greeter_id_, greeter_group_).string(),
                      .session = "nexo-greeter", .desktops = {}, .channel = std::to_string(theirs.fd()), .command = {config_.greeter}};
    if (!out.worker->channel().send(kBegin, start.to_text())) throw std::runtime_error("the login screen doesn't start");
    out.channel = std::move(ours);
    return out;
  }

  void introduce(Channel &greeter, const std::vector<SessionInfo> &sessions) const {
    std::vector<PersonInfo> people = find_people(config_);
    read_homes(people, config_.run_folder / "faces", greeter_group_);
    const auto say = [&greeter](std::string_view kind, std::initializer_list<std::string> parts) {
      std::string text;
      for (const std::string &part : parts) text += (text.empty() ? "" : std::string(1, kPart)) + part;
      greeter.send(kind, text);
    };
    for (const PersonInfo &p : people)
      say(kUser, {p.name, p.shown, p.look, session_for(p.name, sessions), p.picture.string(), p.wallpaper.string()});
    for (const SessionInfo &s : sessions) say(kSession, {s.id, s.name});
    greeter.send(kLast, memory_.user());
    greeter.send(kReady);
  }

  std::string session_for(const std::string &user, const std::vector<SessionInfo> &sessions) const {
    for (const std::string &wanted : {memory_.session_of(user), config_.session})
      if (std::ranges::find(sessions, wanted, &SessionInfo::id) != sessions.end()) return wanted;
    return sessions.empty() ? std::string() : sessions.front().id;
  }

  // What PAM says goes to the screen as it is.
  void hear_worker(std::unique_ptr<Worker> &somebody, Channel &greeter, std::string &user) const {
    const auto message = somebody->channel().receive();
    if (!message) {
      somebody.reset();
      user.clear();
      greeter.send(kRefused);
      return;
    }
    if (message->kind == kAccepted) user = message->text;
    if (!greeter.send(message->kind, message->text)) throw std::runtime_error("the login screen has ended");
    if (message->kind == kRefused) somebody.reset();
  }

  // From a program without rights: nothing here is believed, only looked up.
  void hear_greeter(const Message &message, std::unique_ptr<Worker> &somebody, std::string &user, std::string &session,
                    const std::vector<SessionInfo> &sessions) const {
    if (message.kind == kLogin) {
      somebody.reset();
      user.clear();
      if (good_user_name(message.text)) somebody = std::make_unique<Worker>(entrance(kService, message.text));
    } else if (message.kind == kCancel) {
      somebody.reset();
      user.clear();
    } else if (message.kind == kAnswer) {
      if (somebody && user.empty()) somebody->channel().send(kAnswer, message.text);
    } else if (message.kind == kBegin) {
      if (!somebody || user.empty()) return;  // PAM has agreed to nobody yet
      const auto it = std::ranges::find(sessions, message.text, &SessionInfo::id);
      session = it != sessions.end() ? it->id : session_for(user, sessions);
      if (session.empty()) log_line("there is no session to start");
    }
  }

  PlaceEnd run_session(Worker &worker, const std::string &user, const std::string &id, const std::vector<SessionInfo> &sessions) {
    const auto info = std::ranges::find(sessions, id, &SessionInfo::id);
    const passwd *person = getpwnam(user.c_str());
    if (info == sessions.end() || !person || person->pw_uid == 0) throw std::runtime_error("there is no such session or user");
    const uid_t uid = person->pw_uid;
    const gid_t gid = person->pw_gid;
    // Two sessions of one user would get into each other's way.
    if (!supervisor_.send(kIn, std::to_string(uid))) throw std::runtime_error("nobody knows about this place");
    const auto answer = supervisor_.receive();
    if (!answer || answer->kind != kBegin) return PlaceEnd::Unseen;
    if (!memory_.remember(user, id)) log_line("cannot remember who came in");
    XServer server(config_);
    Start start{.display = server.display(), .cookie_file = server.cookie_for(uid, gid).string(), .session = id,
                .desktops = info->desktops, .channel = {}, .command = info->command};
    if (!config_.wrapper.empty()) start.command.insert(start.command.begin(), config_.wrapper);
    else start.command.front() = find_program(start.command.front(), config_.path);
    if (!worker.channel().send(kBegin, start.to_text())) throw std::runtime_error("the session doesn't start");
    while (true) {
      if (has_ended(worker.pid())) {
        worker.ended();
        return is_shown() ? PlaceEnd::Seen : PlaceEnd::Unseen;  // now, as the server goes to another terminal when it ends
      }
      if (has_ended(server.pid())) {
        server.ended();  // and the session with it, on the way out
        return PlaceEnd::Seen;
      }
      std::vector<pollfd> none;
      wait_for(none);
    }
  }

  const Config &config_;
  const Memory memory_;
  Channel supervisor_;
  uid_t greeter_id_ = 0;
  gid_t greeter_group_ = 0;
};

}  // namespace

PlaceEnd run_place(const Config &config, bool automatic, Channel supervisor) {
  Place place(config, std::move(supervisor));
  return automatic ? place.log_in_automatically() : place.log_in();
}

}  // namespace nexo
