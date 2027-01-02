// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "worker.hpp"

#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "authenticate.hpp"
#include "processes.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

struct Person {
  std::string name, home, shell;
  uid_t user = 0;
  gid_t group = 0;
};

bool look_up(const std::string &name, Person &into) {
  const passwd *found = getpwnam(name.c_str());
  if (!found) return false;
  into = {found->pw_name, found->pw_dir ? found->pw_dir : "", found->pw_shell && *found->pw_shell ? found->pw_shell : "/bin/sh",
          found->pw_uid, found->pw_gid};
  return true;
}

// What a session prints, for people who look for what went wrong. As the user.
int open_log(const Person &person) {
  const fs::path folder = fs::path(person.home) / ".local" / "state" / "nexo";
  std::error_code error;
  fs::create_directories(folder, error);
  constexpr mode_t kPrivate = 0600;
  return open((folder / "session.log").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK, kPrivate);
}

[[noreturn]] void run_program(const Entrance &entrance, const Person &person, Start start, char **environment, int passed) {
  if (setsid() < 0 || !drop_to(person.user, person.group)) {
    std::perror("nexo-login: cannot become the user");
    _exit(1);
  }
  default_signals();
  if (chdir(person.home.c_str()) != 0 && chdir("/") != 0) _exit(1);
  const int nothing = open("/dev/null", O_RDWR | O_CLOEXEC);
  if (nothing < 0 || dup2(nothing, STDIN_FILENO) < 0) _exit(1);
  if (!entrance.greeter) {
    int log = open_log(person);
    if (log < 0) log = nothing;
    if (dup2(log, STDOUT_FILENO) < 0 || dup2(log, STDERR_FILENO) < 0) _exit(1);
  }
  if (passed >= 0 && fcntl(passed, F_SETFD, 0) == -1) _exit(1);
  std::vector<char *> argv = pointers(start.command);
  execve(argv[0], argv.data(), environment);
  std::fprintf(stderr, "nexo-login: cannot start %s: %s\n", argv[0], std::strerror(errno));
  _exit(127);
}

// Everything the session's programs are to know, and nothing of ours.
std::vector<std::string> environment_of(Pam &pam, const Entrance &entrance, const Person &person, const Start &start) {
  std::vector<std::string> out;
  const auto put = [&out](const std::string &line) {
    const std::string name = line.substr(0, line.find('=') + 1);
    std::erase_if(out, [&name](const std::string &other) { return other.starts_with(name); });
    out.push_back(line);
  };
  put("PATH=" + entrance.path);
  for (const char *name : {"LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES", "TZDIR", "LOCALE_ARCHIVE"})
    if (const char *value = std::getenv(name)) put(std::string(name) + "=" + value);
  if (entrance.greeter)  // where the system has put what our own screen needs
    for (const char *name : {"XDG_DATA_DIRS", "FONTCONFIG_FILE", "XCURSOR_PATH", "NEXO_LOGIN_DATA_DIR", "ASAN_OPTIONS", "LSAN_OPTIONS"})
      if (const char *value = std::getenv(name)) put(std::string(name) + "=" + value);
  if (char **from_pam = pam_getenvlist(pam.get())) {
    for (char **line = from_pam; *line; ++line) {
      put(*line);
      std::free(*line);
    }
    std::free(from_pam);
  }
  // Last, as these are not PAM's to change.
  put("HOME=" + person.home);
  put("USER=" + person.name);
  put("LOGNAME=" + person.name);
  put("SHELL=" + person.shell);
  put("DISPLAY=" + start.display);
  put("XAUTHORITY=" + start.cookie_file);
  if (!start.channel.empty()) put("NEXO_LOGIN_CHANNEL=" + start.channel);
  return out;
}

// Until it ends. A signal to end us is one for the session first.
void wait_for_session(pid_t session, const sigset_t &signals) {
  while (true) {
    int status = 0;
    const pid_t ended = waitpid(session, &status, WNOHANG);
    if (ended == session || (ended < 0 && errno != EINTR)) return;
    int number = 0;
    if (sigwait(&signals, &number) != 0) continue;
    if (number == SIGCHLD) continue;
    pid_t child = session;
    stop_process(child);
    return;
  }
}

int open_session(Pam &pam, const Entrance &entrance, const Person &person, Start start, int passed, const sigset_t &signals) {
  bool ok = true;
  const auto tell = [&](const std::string &name, const std::string &value) { ok = pam.set(name, value) && ok; };
  tell("XDG_SESSION_TYPE", "x11");
  tell("XDG_SESSION_CLASS", entrance.greeter ? "greeter" : "user");
  tell("XDG_SESSION_DESKTOP", start.session);
  if (!start.desktops.empty()) tell("XDG_CURRENT_DESKTOP", start.desktops);
  if (!entrance.seat.empty()) tell("XDG_SEAT", entrance.seat);
  if (entrance.terminal.starts_with("tty")) tell("XDG_VTNR", entrance.terminal.substr(3));
  tell("DISPLAY", start.display);
#ifdef PAM_XDISPLAY
  ok = pam.check(pam_set_item(pam.get(), PAM_XDISPLAY, start.display.c_str())) == PAM_SUCCESS && ok;
#endif
  if (!ok || initgroups(person.name.c_str(), person.group) != 0) return 1;
  // Where a home folder is opened with the password, that is in here.
  if (pam.check(pam_setcred(pam.get(), PAM_ESTABLISH_CRED)) != PAM_SUCCESS) return 1;
  int result = 1;
  if (pam.check(pam_open_session(pam.get(), 0)) == PAM_SUCCESS) {
    std::vector<std::string> lines = environment_of(pam, entrance, person, start);
    const std::vector<char *> environment = pointers(lines);
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) run_program(entrance, person, std::move(start), const_cast<char **>(environment.data()), passed);
    if (child > 0) {
      wait_for_session(child, signals);
      kill(-child, SIGHUP);  // what it has left behind in its group
      result = 0;
    }
    pam.check(pam_close_session(pam.get(), 0));
  }
  pam_setcred(pam.get(), PAM_DELETE_CRED);
  return result;
}

int work(Channel channel, const Entrance &entrance, int passed) {
  sigset_t signals;
  sigemptyset(&signals);
  for (const int number : {SIGTERM, SIGINT, SIGHUP, SIGCHLD}) sigaddset(&signals, number);
  Pam pam(channel, entrance.service, entrance.user, entrance.terminal);
  // While PAM asks, a signal simply ends us: nobody is in yet.
  const bool known = (!entrance.ask || pam.authenticate()) && pam.allow();
  Person person;
  // root has no place on a desktop, and a login screen is no place to try its password.
  if (!known || !look_up(pam.user(), person) || person.user == 0) {
    syslog(LOG_AUTHPRIV | LOG_NOTICE, "refused a login for %s", entrance.user.c_str());
    channel.send(kRefused);
    return 1;
  }
  sigprocmask(SIG_BLOCK, &signals, nullptr);
  // One that is ignored, as this is by default, need not be kept for sigwait().
  signal(SIGCHLD, [](int) {});
  if (!channel.send(kAccepted, person.name)) return 1;
  auto begin = channel.receive();
  if (!begin || begin->kind != kBegin) return 1;
  Start start = Start::from_text(begin->text);
  if (start.command.empty()) return 1;
  channel.close();
  return open_session(pam, entrance, person, std::move(start), passed, signals);
}

}  // namespace

std::string Start::to_text() const {
  std::string out = display + "\n" + cookie_file + "\n" + session + "\n" + desktops + "\n" + channel;
  for (const std::string &word : command) out += "\n" + word;
  return out;
}

Start Start::from_text(const std::string &text) {
  Start out;
  std::vector<std::string *> places{&out.display, &out.cookie_file, &out.session, &out.desktops, &out.channel};
  std::size_t at = 0;
  for (std::size_t i = 0; at <= text.size(); ++i) {
    const std::size_t end = std::min(text.find('\n', at), text.size());
    const std::string part = text.substr(at, end - at);
    if (i < places.size()) *places[i] = part;
    else out.command.push_back(part);
    at = end + 1;
  }
  return out;
}

Worker::Worker(const Entrance &entrance, int passed) {
  auto [ours, theirs] = Channel::make();
  std::fflush(nullptr);
  pid_ = fork_plain();
  if (pid_ < 0) throw std::system_error(errno, std::generic_category(), "fork");
  if (pid_ == 0) {
    ours.close();
    int result = 1;
    try {
      result = work(std::move(theirs), entrance, passed);
    } catch (const std::exception &error) {
      std::fprintf(stderr, "nexo-login: %s\n", error.what());
    }
    std::fflush(nullptr);
    _exit(result);
  }
  channel_ = std::move(ours);
}

Worker::~Worker() {
  channel_.close();
  stop_process(pid_);
}

}  // namespace nexo
