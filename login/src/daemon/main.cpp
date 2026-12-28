// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The login manager: shows the login screen, lets people in, and shows it
// again when they are gone. It has no graphics itself, as it runs as root.
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include "config.hpp"
#include "i18n.hpp"
#include "people.hpp"
#include "processes.hpp"
#include "server.hpp"
#include "worker.hpp"

namespace nexo {

namespace {

constexpr const char *kService = "nexo-login", *kAutoService = "nexo-login-auto", *kGreeterService = "nexo-login-greeter";

int signal_pipe[2] = {-1, -1};  // 'c': a child has ended, 'q': quit

extern "C" void on_signal(int number) {
  const int saved = errno;
  const char what = number == SIGCHLD ? 'c' : 'q';
  [[maybe_unused]] const ssize_t written = write(signal_pipe[1], &what, 1);  // a full pipe wakes us up as well
  errno = saved;
}

void install_signals() {
  if (pipe(signal_pipe) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
  for (const int fd : signal_pipe)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1)
      throw std::system_error(errno, std::generic_category(), "fcntl");
  struct sigaction action {};
  action.sa_handler = on_signal;
  action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP, SIGCHLD})
    if (sigaction(number, &action, nullptr) != 0) throw std::system_error(errno, std::generic_category(), "sigaction");
  signal(SIGPIPE, SIG_IGN);
}

struct Quit {};  // thrown when we are told to end; all destructors run on the way

void log_line(const std::string &text) { std::fprintf(stderr, "nexo-login: %s\n", text.c_str()); }

// Whether this child has ended. Its ID is free for others from then on.
bool has_ended(pid_t pid) { return pid > 0 && waitpid(pid, nullptr, WNOHANG) == pid; }

class LoginManager {
 public:
  explicit LoginManager(Config config) : config_(std::move(config)), memory_(config_.state_folder) {}

  void run() {
    prepare_folders();
    if (!config_.auto_login.empty()) auto_login();
    while (true) {
      try {
        log_in();
      } catch (const std::exception &error) {
        log_line(error.what());
      }
      slow_down();
    }
  }

 private:
  struct Greeter {
    std::unique_ptr<Worker> worker;
    Channel channel;
  };

  void prepare_folders() {
    const passwd *greeter = getpwnam(config_.greeter_user.c_str());
    if (!greeter || greeter->pw_uid == 0) throw std::runtime_error("there is no user " + config_.greeter_user + " for the login screen");
    greeter_id_ = greeter->pw_uid;
    greeter_group_ = greeter->pw_gid;
    // Others may pass through it to their own cookie, but not look around.
    constexpr mode_t kPass = 0711, kPrivate = 0700, kGroup = 0750;
    const auto make = [](const std::filesystem::path &folder, mode_t mode, gid_t group) {
      std::filesystem::create_directories(folder);
      if (chown(folder.c_str(), 0, group) != 0 || chmod(folder.c_str(), mode) != 0)
        throw std::system_error(errno, std::generic_category(), folder.string());
    };
    make(config_.run_folder, kPass, 0);
    make(config_.run_folder / "faces", kGroup, greeter_group_);
    make(config_.state_folder, kPrivate, 0);
  }

  // Not faster than somebody can see what is wrong, and not without end.
  void slow_down() {
    using Clock = std::chrono::steady_clock;
    constexpr std::size_t kMost = 6;
    constexpr auto kWithin = std::chrono::seconds(30);
    const auto now = Clock::now();
    rounds_.push_back(now);
    while (now - rounds_.front() > kWithin) rounds_.pop_front();
    if (rounds_.size() >= kMost) throw std::runtime_error("the login screen doesn't stay up");
  }

  std::string terminal() const { return config_.terminal > 0 ? "tty" + std::to_string(config_.terminal) : "console"; }
  Entrance entrance(const char *service, const std::string &user) const {
    return {.service = service, .user = user, .ask = true, .terminal = terminal(), .seat = config_.seat, .greeter = false, .path = config_.path};
  }

  // Waits for one of these, or a child that has ended. Throws Quit.
  void wait_for(std::vector<pollfd> &fds) const {
    fds.push_back({signal_pipe[0], POLLIN, 0});
    const int ready = poll(fds.data(), static_cast<nfds_t>(fds.size()), -1);
    if (ready < 0 && errno != EINTR) throw std::system_error(errno, std::generic_category(), "poll");
    std::array<char, 64> what{};
    for (ssize_t n; (n = read(signal_pipe[0], what.data(), what.size())) > 0;)
      if (std::string_view(what.data(), static_cast<std::size_t>(n)).find('q') != std::string_view::npos) throw Quit();
    fds.pop_back();
    if (ready < 0)
      for (pollfd &fd : fds) fd.revents = 0;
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
      say(kUser, {p.name, p.shown, p.look, session_for(p.name, sessions), p.picture.string()});
    for (const SessionInfo &s : sessions) say(kSession, {s.id, s.name});
    greeter.send(kLast, memory_.user());
    greeter.send(kReady);
  }

  std::string session_for(const std::string &user, const std::vector<SessionInfo> &sessions) const {
    for (const std::string &wanted : {memory_.session_of(user), config_.session})
      if (std::ranges::find(sessions, wanted, &SessionInfo::id) != sessions.end()) return wanted;
    return sessions.empty() ? std::string() : sessions.front().id;
  }

  // The login screen, until somebody is let in or it ends.
  void log_in() {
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
    run_session(*somebody, user, session, sessions);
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

  void run_session(Worker &worker, const std::string &user, const std::string &id, const std::vector<SessionInfo> &sessions) {
    const auto info = std::ranges::find(sessions, id, &SessionInfo::id);
    const passwd *person = getpwnam(user.c_str());
    if (info == sessions.end() || !person || person->pw_uid == 0) throw std::runtime_error("there is no such session or user");
    const uid_t uid = person->pw_uid;
    const gid_t gid = person->pw_gid;
    if (!memory_.remember(user, id)) log_line("cannot remember who came in");
    XServer server(config_);
    Start start{.display = server.display(), .cookie_file = server.cookie_for(uid, gid).string(), .session = id,
                .desktops = info->desktops, .channel = {}, .command = info->command};
    if (!config_.wrapper.empty()) start.command.insert(start.command.begin(), config_.wrapper);
    else start.command.front() = find_program(start.command.front(), config_.path);
    if (!worker.channel().send(kBegin, start.to_text())) throw std::runtime_error("the session doesn't start");
    while (true) {
      if (has_ended(worker.pid())) return worker.ended();
      if (has_ended(server.pid())) return server.ended();  // and the session with it, on the way out
      std::vector<pollfd> none;
      wait_for(none);
    }
  }

  // Once, when the computer starts: who logs out wants to see the login screen.
  void auto_login() {
    try {
      const std::vector<SessionInfo> sessions = find_sessions(config_.session_folders, config_.path);
      Entrance how = entrance(kAutoService, config_.auto_login);
      how.ask = false;
      Worker worker(how);
      const auto answer = worker.channel().receive();
      if (!answer || answer->kind != kAccepted) throw std::runtime_error("PAM doesn't let " + config_.auto_login + " in without a password");
      run_session(worker, answer->text, session_for(answer->text, sessions), sessions);
    } catch (const std::exception &error) {
      log_line(error.what());
    }
  }

  const Config config_;
  const Memory memory_;
  uid_t greeter_id_ = 0;
  gid_t greeter_group_ = 0;
  std::deque<std::chrono::steady_clock::time_point> rounds_;
};

}  // namespace

}  // namespace nexo

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain(NDE_TEXT_DOMAIN, NEXO_LOCALE_DIR);
  constexpr int kUsageError = 2;
  std::string file = NEXO_CONFIG_FILE;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--config" && i + 1 < argc) {
      file = argv[++i];
    } else if (arg == "--version") {
      std::printf("nexo-login %s\n", NEXO_LOGIN_VERSION);
      return 0;
    } else if (arg == "--help") {
      std::fputs(_("Usage: nexo-login [OPTION]...\n"
                   "The login manager of the Nexo Desktop Environment. The system starts it.\n\n"
                   "  --config FILE  read FILE instead of the usual settings\n"
                   "  --version      show the version and exit\n"
                   "  --help         show this help and exit\n"),
                 stdout);
      return 0;
    } else {
      std::fprintf(stderr, _("nexo-login: unknown or incomplete option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }
  if (geteuid() != 0) {
    std::fputs(_("nexo-login: only the system can let people in; this has to run as root\n"), stderr);
    return 1;
  }
  openlog("nexo-login", LOG_PID, LOG_AUTHPRIV);
  nexo::Config config;
  std::vector<std::string> warnings;
  if (!nexo::read_config(file, config, warnings)) nexo::log_line("no settings in " + file + ", so all is as usual");
  for (const std::string &warning : warnings) nexo::log_line(file + ": " + warning);
  umask(022);
  // Files that are for us alone are made so; what we inherit isn't for sessions.
  try {
    nexo::install_signals();
    nexo::LoginManager(std::move(config)).run();
  } catch (const nexo::Quit &) {
    return 0;
  } catch (const std::exception &error) {
    nexo::log_line(error.what());
    return 1;
  }
}
