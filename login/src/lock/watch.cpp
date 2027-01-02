// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Runs with the desktop and locks the screen when nobody has been there for a
// while, before the computer sleeps, and when the system says so. The screensaver comes
// by the same clock.
#include <NTK/Ntk.H>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "dbus.hpp"
#include "idle.hpp"
#include "objects.hpp"
#include "quit_signals.hpp"
#include "settings_client.hpp"

namespace nexo {

namespace {

constexpr const char *kLogin = "org.freedesktop.login1", *kLoginPath = "/org/freedesktop/login1", *kManager = "org.freedesktop.login1.Manager",
                     *kSessionInterface = "org.freedesktop.login1.Session";

bool running = true;

class Watch {
 public:
  Watch() : settings_([this] { look(); }) {
    try {
      bus_ = std::make_unique<nde::DBus>(DBUS_BUS_SYSTEM, [this](DBusMessage *message) { return hear(message); });
    } catch (const std::runtime_error &error) {
      std::fprintf(stderr, "nexo-lock-watch: only the time is watched: %s\n", error.what());
    }
    if (bus_) {
      bus_->listen(std::string("type='signal',sender='") + kLogin + "',interface='" + kManager + "',member='PrepareForSleep'");
      ask_session();
      hold_sleep();
    }
    look();
  }
  ~Watch() {
    Ntk::remove_timeout(on_look, this);
    stop_saver();
    let_sleep();
  }
  Watch(const Watch &) = delete;
  Watch &operator=(const Watch &) = delete;

 private:
  // The object of our session, whose signals say when to lock it.
  void ask_session() {
    const char *id = std::getenv("XDG_SESSION_ID");
    if (!id || !*id) return;
    nde::Message m = nde::method_call(kLogin, kLoginPath, kManager, "GetSession");
    if (!m || !dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &id, DBUS_TYPE_INVALID)) return;
    bus_->call(std::move(m), [this](DBusMessage *answer) {
      DBusMessageIter it;
      if (!answer || !dbus_message_iter_init(answer, &it)) return;
      session_ = nde::read_string(&it);
      if (nde::valid_target(kLogin, session_))
        bus_->listen(std::string("type='signal',sender='") + kLogin + "',interface='" + kSessionInterface + "',path='" + session_ + "',member='Lock'");
    });
  }

  bool hear(DBusMessage *message) {
    if (dbus_message_is_signal(message, kSessionInterface, "Lock")) {
      const char *path = dbus_message_get_path(message);
      if (path && session_ == path) lock();
      return true;
    }
    if (!dbus_message_is_signal(message, kManager, "PrepareForSleep")) return false;
    dbus_bool_t going = FALSE;
    if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_BOOLEAN, &going, DBUS_TYPE_INVALID)) return true;
    if (!going) {
      hold_sleep();
      return true;
    }
    if (settings_.available() ? settings_.on(nde::kLockOnSleep) : true) lock();
    let_sleep();  // the screen is covered now
    return true;
  }

  // The system waits with sleeping until this is closed, for a few seconds.
  void hold_sleep() {
    if (hold_ >= 0) return;
    nde::Message m = nde::method_call(kLogin, kLoginPath, kManager, "Inhibit");
    const char *what = "sleep", *who = "Nexo Desktop Environment", *why = "The screen is locked first", *mode = "delay";
    if (!m || !dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &what, DBUS_TYPE_STRING, &who, DBUS_TYPE_STRING, &why, DBUS_TYPE_STRING, &mode,
                                        DBUS_TYPE_INVALID))
      return;
    bus_->call(std::move(m), [this](DBusMessage *answer) {
      int fd = -1;
      if (!answer || !dbus_message_get_args(answer, nullptr, DBUS_TYPE_UNIX_FD, &fd, DBUS_TYPE_INVALID)) return;
      let_sleep();
      hold_ = fd;
      fcntl(hold_, F_SETFD, FD_CLOEXEC);
    });
  }
  void let_sleep() {
    if (hold_ >= 0) close(std::exchange(hold_, -1));
  }

  // Comes back when the screen is locked, or can't be.
  void lock() {
    std::array<int, 2> ready{};
    if (pipe(ready.data()) != 0) return std::perror("nexo-lock-watch: pipe");
    fcntl(ready[0], F_SETFD, FD_CLOEXEC);
    const std::string number = std::to_string(ready[1]);
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0) {
      // Not our child for long, so nobody has to wait for it.
      if (fork() != 0) _exit(0);
      setsid();
      execlp("nexo-lock", "nexo-lock", "--ready-fd", number.c_str(), nullptr);
      std::perror("nexo-lock-watch: cannot start nexo-lock");
      _exit(127);
    }
    close(ready[1]);
    while (child > 0 && waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    constexpr int kPatienceMs = 4000;  // the system doesn't wait longer than five seconds
    pollfd wait{ready[0], POLLIN, 0};
    while (poll(&wait, 1, kPatienceMs) < 0 && errno == EINTR) {}
    close(ready[0]);
    stop_saver();  // the locked screen has one of its own
  }

  void look() {
    Ntk::remove_timeout(on_look, this);
    if (idle_.server_gone()) {
      running = false;
      return;
    }
    constexpr double kMinute = 60, kSeldom = 60, kSoonest = 1;
    const double after = settings_.available() ? settings_.number(nde::kLockAfter) * kMinute : 0;
    double next = kSeldom;
    if (after > 0) {
      const double idle = idle_.seconds();
      // Once for each time that nobody is there.
      if (idle < after) locked_ = false;
      else if (!std::exchange(locked_, true)) lock();
      if (!locked_) next = std::clamp(after - idle, kSoonest, kSeldom);
    }
    next = std::min({next, save_when_idle(), sleep_when_idle()});
    Ntk::add_timeout(next, on_look, this);
  }

  // The screensaver, once each time nobody is there; returns when to look again.
  double save_when_idle() {
    constexpr double kMinute = 60, kSeldom = 60, kSoonest = 1;
    if (saver_ > 0 && waitpid(saver_, nullptr, WNOHANG) == saver_) saver_ = -1;  // somebody was back
    const double after = settings_.available() && !settings_.text(nde::kScreensaver).empty() ? settings_.number(nde::kScreensaverAfter) * kMinute : 0;
    if (after <= 0) return kSeldom;
    const double idle = idle_.seconds();
    if (idle < after) saved_ = false;
    else if (!std::exchange(saved_, true) && !locked_ && saver_ <= 0) start_saver();
    return saved_ ? kSeldom : std::clamp(after - idle, kSoonest, kSeldom);
  }
  void start_saver() {
    std::fflush(nullptr);
    saver_ = fork();
    if (saver_ != 0) return;
    execlp("nexo-screensaver", "nexo-screensaver", nullptr);
    std::perror("nexo-lock-watch: cannot start nexo-screensaver");
    _exit(127);
  }
  void stop_saver() {
    if (saver_ <= 0) return;
    kill(saver_, SIGTERM);
    while (waitpid(saver_, nullptr, 0) < 0 && errno == EINTR) {}
    saver_ = -1;
  }

  // Asks for it once each time nobody is there; returns when to look again.
  double sleep_when_idle() {
    constexpr double kMinute = 60, kSeldom = 60, kSoonest = 1;
    const double after = settings_.available() ? settings_.number(nde::kSleepAfter) * kMinute : 0;
    if (after <= 0 || !bus_) return kSeldom;
    const double idle = idle_.seconds();
    if (idle < after) slept_ = false;
    else if (!std::exchange(slept_, true)) {
      nde::Message m = nde::method_call(kLogin, kLoginPath, kManager, "Suspend");
      const dbus_bool_t may_ask = FALSE;  // nobody is there to answer
      if (m && dbus_message_append_args(m.get(), DBUS_TYPE_BOOLEAN, &may_ask, DBUS_TYPE_INVALID))
        bus_->call(std::move(m), [](DBusMessage *answer) {
          if (!answer) std::fputs("nexo-lock-watch: the system refuses to sleep\n", stderr);
        });
    }
    return slept_ ? kSeldom : std::clamp(after - idle, kSoonest, kSeldom);
  }

  static void on_look(void *self) { static_cast<Watch *>(self)->look(); }

  nde::Idle idle_;
  std::unique_ptr<nde::DBus> bus_;
  std::string session_;
  int hold_ = -1;
  pid_t saver_ = -1;
  bool locked_ = false, slept_ = false, saved_ = false;
  nde::SettingsClient settings_;  // last: it may report while it is made
};

}  // namespace

}  // namespace nexo

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  if (argc > 1) {
    const bool version = std::string_view(argv[1]) == "--version";
    std::fprintf(version ? stdout : stderr, version ? "nexo-lock-watch %s\n" : "nexo-lock-watch %s: takes no options but --version\n", NEXO_LOGIN_VERSION);
    return version ? 0 : 2;
  }
  if (!nde::on_quit_signals([] { nexo::running = false; })) std::fputs("nexo-lock-watch: cannot set up signals\n", stderr);
  nexo::Watch watch;
  while (nexo::running) Ntk::wait(1e20);
}
