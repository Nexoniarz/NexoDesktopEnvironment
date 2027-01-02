// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The locked screen. Three processes: one that only keeps the screen covered
// and starts the window again if that should crash, the window, and one that
// asks PAM, which may take its time.
#include <X11/Xlib.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <thread>

#include "authenticate.hpp"
#include "channel.hpp"
#include "door.hpp"
#include "i18n.hpp"
#include "lock_window.hpp"

namespace nexo {

namespace {

// Our own rules, or else those of the console, which every system has.
constexpr const char *kServices[] = {"nexo-lock", "login"};

// Black, over everything, and below the window that asks for the password.
class Cover {
 public:
  explicit Cover(Display *display) : display_(display), root_(DefaultRootWindow(display)) {
    const std::string name = "_NEXO_LOCK_S" + std::to_string(DefaultScreen(display));
    atom_ = XInternAtom(display, name.c_str(), False);
  }
  // Somebody else has locked it already.
  bool is_locked() const { return XGetSelectionOwner(display_, atom_) != None; }

  bool show() {
    XSetWindowAttributes how{};
    how.override_redirect = True;
    how.background_pixel = BlackPixel(display_, DefaultScreen(display_));
    // Larger than any screen can get, for one that is plugged in later.
    constexpr unsigned kSide = 32767;
    window_ = XCreateWindow(display_, root_, 0, 0, kSide, kSide, 0, CopyFromParent, InputOutput, CopyFromParent,
                            CWOverrideRedirect | CWBackPixel, &how);
    XSetSelectionOwner(display_, atom_, window_, CurrentTime);
    if (XGetSelectionOwner(display_, atom_) != window_) return false;
    XMapRaised(display_, window_);
    XSync(display_, False);
    return true;
  }
  // While there is no window that has the keyboard, nothing is typed into programs.
  void hold() {
    XRaiseWindow(display_, window_);
    XSetInputFocus(display_, window_, RevertToNone, CurrentTime);
    XSync(display_, False);
  }

 private:
  Display *const display_;
  const Window root_;
  Atom atom_ = None;
  Window window_ = None;
};

// Asks PAM each time the window wants to know, until the window is gone.
[[noreturn]] void check_passwords(Channel channel, const std::string &service, const std::string &user, const std::string &display) {
  while (true) {
    const auto message = channel.receive();
    if (!message) _exit(0);
    if (message->kind != kLogin) continue;  // such as an answer that came too late
    bool good = false, cancelled = false;
    {
      Pam pam(channel, service, user, display);
      good = pam.authenticate() && pam.user() == user;
      cancelled = pam.cancelled();
      if (good) pam_setcred(pam.get(), PAM_REINITIALIZE_CRED);  // such as a ticket that has run out
    }
    if (!cancelled) channel.send(good ? kAccepted : kRefused, good ? user : std::string());
  }
}

pid_t start_checker(Channel &window_end, const std::string &service, const std::string &user, const std::string &display) {
  auto [ours, theirs] = Channel::make();
  std::fflush(nullptr);
  const pid_t child = fork();
  if (child == 0) {
    ours.close();
    check_passwords(std::move(theirs), service, user, display);
  }
  window_end = std::move(ours);
  return child;
}

void end_child(pid_t child) {
  if (child <= 0) return;
  kill(child, SIGKILL);  // it has nothing to tidy up
  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
}

int run(Display *display, const std::string &service, const std::string &user, int ready, bool switch_user) {
  Cover cover(display);
  if (cover.is_locked()) {
    if (!switch_user || knock().send(kSwitch)) return 0;
    std::fputs("nexo-lock: there is no nexo-login that could let somebody else in\n", stderr);
    return 1;
  }
  if (!cover.show()) {
    std::fputs("nexo-lock: cannot cover the screen\n", stderr);
    return 1;
  }
  while (true) {
    cover.hold();
    Channel channel;
    const pid_t checker = start_checker(channel, service, user, DisplayString(display));
    std::fflush(nullptr);
    const pid_t window = fork();
    if (window == 0) {
      close(ConnectionNumber(display));  // the other process goes on with it
      _exit(show_lock_window(std::move(channel), user, ready, switch_user));
    }
    switch_user = false;  // once is enough
    channel.close();
    int status = 0;
    while (window > 0 && waitpid(window, &status, 0) < 0 && errno == EINTR) {}
    end_child(checker);
    // Only this one way of ending says that the password was right.
    if (window > 0 && WIFEXITED(status) && WEXITSTATUS(status) == kUnlocked) return 0;
    std::fputs("nexo-lock: the window has ended, so there is a new one\n", stderr);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
}

}  // namespace

}  // namespace nexo

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  for (const char *domain : {NDE_TEXT_DOMAIN, "nde"}) {
    bindtextdomain(domain, NEXO_LOCALE_DIR);
    bind_textdomain_codeset(domain, "UTF-8");
  }
  constexpr int kUsageError = 2;
  int ready = -1;
  bool switch_user = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--version") {
      std::printf("nexo-lock %s\n", NEXO_LOGIN_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-lock [OPTION]\n"
                   "Locks the screen until the user's password is typed.\n\n"
                   "  --switch-user  then let somebody else log in; needs nexo-login\n"
                   "  --ready-fd N   write a byte to this file descriptor when it is locked\n"
                   "  --version      show the version and exit\n"
                   "  --help         show this help and exit\n"),
                 stdout);
      return 0;
    }
    if (arg == "--switch-user") {
      switch_user = true;
      continue;
    }
    const std::string_view next = i + 1 < argc ? argv[i + 1] : "";
    const auto [end, error] = std::from_chars(next.data(), next.data() + next.size(), ready);
    if (arg != "--ready-fd" || error != std::errc() || end != next.data() + next.size() || ready < 0) {
      std::fprintf(stderr, _("nexo-lock: unknown or incomplete option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
    ++i;
  }
  const passwd *person = getpwuid(getuid());
  if (!person) {
    std::fputs(_("nexo-lock: the system doesn't know who you are, so it could not let you in again\n"), stderr);
    return 1;
  }
  const std::string user = person->pw_name;
  std::string service;
  for (const char *one : nexo::kServices)
    if (service.empty() && nexo::has_service(one)) service = one;
  if (service.empty()) {
    std::fputs(_("nexo-lock: PAM has no rules for this, so it could not let you in again\n"), stderr);
    return 1;
  }
  Display *display = XOpenDisplay(nullptr);
  if (!display) {
    std::fputs(_("nexo-lock: there is no X server\n"), stderr);
    return 1;
  }
  fcntl(ConnectionNumber(display), F_SETFD, FD_CLOEXEC);
  signal(SIGPIPE, SIG_IGN);
  // A session that closes its terminal, or a slip with Ctrl+C, must not open it.
  for (const int number : {SIGHUP, SIGINT, SIGTERM}) signal(number, SIG_IGN);
  return nexo::run(display, service, user, ready, switch_user);
}
