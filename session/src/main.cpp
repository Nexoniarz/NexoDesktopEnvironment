// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The session: what a display manager or startx runs. When it ends, the
// session ends.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include "alive.hpp"
#include "apps.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "parts.hpp"
#include "x11.hpp"

namespace {

int signal_pipe[2] = {-1, -1};  // a signal becomes a byte: 'c' a child ended, 'q' quit

extern "C" void on_signal(int number) {
  const int saved = errno;
  const char what = number == SIGCHLD ? 'c' : 'q';
  // A full pipe means there is plenty to wake up for already.
  [[maybe_unused]] const ssize_t written = write(signal_pipe[1], &what, 1);
  errno = saved;
}

bool install_signals() {
  if (pipe(signal_pipe) != 0) return false;
  for (const int fd : signal_pipe)
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1) return false;
  struct sigaction action {};
  action.sa_handler = on_signal;
  action.sa_flags = SA_RESTART;
  sigemptyset(&action.sa_mask);
  for (const int number : {SIGINT, SIGTERM, SIGHUP, SIGCHLD})
    if (sigaction(number, &action, nullptr) != 0) return false;
  return true;
}

bool has_session_bus() {
  if (const char *address = std::getenv("DBUS_SESSION_BUS_ADDRESS"); address && *address) return true;
  const char *folder = std::getenv("XDG_RUNTIME_DIR");  // where libdbus looks as well
  std::error_code error;
  return folder && *folder && std::filesystem::exists(std::filesystem::path(folder) / "bus", error);
}

// What programs ask to know where they are.
void set_environment() {
  constexpr int kReplace = 1, kKeep = 0;
  setenv("XDG_CURRENT_DESKTOP", "NDE", kReplace);
  setenv("XDG_SESSION_DESKTOP", "nde", kKeep);
  setenv("XDG_SESSION_TYPE", "x11", kReplace);
  unsetenv("WAYLAND_DISPLAY");  // toolkits would rather go there
  // These look for the socket "wayland-0" even so, and it may be there: a bridge
  // for programs that only know Wayland has it. Our panels need X11.
  setenv("NTK_BACKEND", "x11", kReplace);
  setenv("GDK_BACKEND", "x11,wayland", kKeep);
  setenv("QT_QPA_PLATFORMTHEME", "qt5ct", kKeep);  // of Qt 5 and 6; nexo-settingsd sets the colours
  // These would win over the choice in the settings, which can change while we run.
  bool pointer = false;
  nde::read_lines(nde::config_file("settings.conf"), [&pointer](std::string_view name, const std::string &value) {
    pointer = pointer || (name == "cursor-theme" && !value.empty());
  });
  if (pointer)
    for (const char *name : {"XCURSOR_THEME", "XCURSOR_SIZE"}) unsetenv(name);
  setenv("NEXO_SESSION_PID", std::to_string(getpid()).c_str(), kReplace);
}

// Programs the bus or systemd starts need to know the display as well.
void tell_bus() {
  const int error = nde::launch({"dbus-update-activation-environment", "--systemd", "DISPLAY",
                                 "XAUTHORITY", "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE",
                                 "QT_QPA_PLATFORMTHEME", "NTK_BACKEND", "GDK_BACKEND"}, {});
  if (error)
    std::fprintf(stderr, "nexo-session: cannot tell the bus about the display: %s\n",
                 std::strerror(error));
}

bool has_window_manager(const nde::X11 &x) {
  const xcb_atom_t check = x.atom("_NET_SUPPORTING_WM_CHECK");
  const auto window = x.values(x.root(), check, XCB_ATOM_WINDOW, 1);
  // It has to name itself: the note of one that has crashed is still there.
  return !window.empty() && x.values(window[0], check, XCB_ATOM_WINDOW, 1) == window;
}

bool has_compositor(const nde::X11 &x) {
  const nde::Reply<xcb_get_selection_owner_reply_t> owner(xcb_get_selection_owner_reply(
      x.conn(), xcb_get_selection_owner(x.conn(), x.atom("_NET_WM_CM_S0")), nullptr));
  return owner && owner->owner != XCB_WINDOW_NONE;
}

void autostart() {
  const nde::AppContext context = nde::AppContext::from_environment();
  for (const nde::App &app : nde::autostart_programs(nde::config_folders(), context)) {
    if (app.terminal) continue;  // nobody wants a terminal with each login
    if (const int error = nde::launch(app.command, app.folder))
      std::fprintf(stderr, "nexo-session: cannot start %s: %s\n", app.id.c_str(), std::strerror(error));
  }
}

// How long a part may be silent. NEXO_SESSION_PATIENCE has other seconds, for tests and debuggers; 0: forever.
nde::Parts::Clock::duration patience() {
  constexpr std::chrono::seconds kUsual{8};
  constexpr unsigned kMost = 3600;
  const char *const text = std::getenv("NEXO_SESSION_PATIENCE");
  if (!text) return kUsual;
  const std::string_view number(text);
  unsigned seconds = 0;
  const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), seconds);
  if (error == std::errc() && end == number.data() + number.size() && seconds <= kMost) return std::chrono::seconds(seconds);
  std::fprintf(stderr, "nexo-session: NEXO_SESSION_PATIENCE isn't a number of seconds up to %u\n", kMost);
  return kUsual;
}

// Waits as long as the parts would have to, if a program has the X server for itself.
void ask_server(const nde::X11 &x) {
  const nde::Reply<xcb_get_input_focus_reply_t> answer(xcb_get_input_focus_reply(x.conn(), xcb_get_input_focus(x.conn()), nullptr));
}

// Until a signal says so, the X server is gone, or a vital part is.
int run_until_end(nde::Parts &parts, const nde::X11 &x) {
  constexpr int kLookForUpdates = 5000;  // milliseconds
  auto looked = nde::Parts::Clock::now(), listened = looked;
  while (true) {
    std::array<pollfd, 2> fds{{{signal_pipe[0], POLLIN, 0},
                               {xcb_get_file_descriptor(x.conn()), POLLIN, 0}}};
    if (poll(fds.data(), fds.size(), static_cast<int>(nde::kAliveEvery.count())) < 0 && errno != EINTR) {
      std::perror("nexo-session: poll");
      return 1;
    }
    if (const auto now = nde::Parts::Clock::now(); now - looked >= std::chrono::milliseconds(kLookForUpdates)) {
      looked = now;
      parts.renew();
    }
    if (const auto begun = nde::Parts::Clock::now(); begun - listened >= nde::kAliveEvery) {
      constexpr std::chrono::seconds kHeldUp{1};
      ask_server(x);
      const auto now = nde::Parts::Clock::now();
      if (now - listened > nde::kAliveEvery + kHeldUp) parts.forgive(now);
      else parts.end_hung(now);
      listened = now;
    }
    while (const nde::Reply<xcb_generic_event_t> event{xcb_poll_for_event(x.conn())}) {}
    if (xcb_connection_has_error(x.conn())) return 0;  // the X server has ended
    bool child = false;
    std::array<char, 64> what{};
    for (ssize_t n; (n = read(signal_pipe[0], what.data(), what.size())) > 0;) {
      const std::string_view got(what.data(), static_cast<std::size_t>(n));
      if (got.find('q') != std::string_view::npos) return 0;
      child = true;
    }
    const auto outcome = child ? parts.look_after(nde::Parts::Clock::now()) : nde::Parts::Outcome::GoesOn;
    if (outcome == nde::Parts::Outcome::LogOut) return 0;
    if (outcome == nde::Parts::Outcome::Hopeless) {
      std::fputs("nexo-session: no session without a window manager\n", stderr);
      return 1;
    }
  }
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-session %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-session [OPTION]\n"
                   "Starts the Nexo Desktop Environment and runs until it ends.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-session: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  const nde::X11 x;
  if (!x.ok()) {
    std::fputs(_("nexo-session: there is no X server to start the desktop on\n"), stderr);
    return 1;
  }
  if (has_window_manager(x)) {
    std::fputs(_("nexo-session: another desktop is running on this display\n"), stderr);
    return 1;
  }
  if (!has_session_bus()) {
    // Runs us again, with a bus that ends when we do.
    execlp("dbus-run-session", "dbus-run-session", "--", argv[0], nullptr);
    std::perror("nexo-session: no session bus, and no dbus-run-session");
  }
  if (!install_signals()) {
    std::perror("nexo-session: cannot set up signals");
    return 1;
  }
  set_environment();
  tell_bus();

  nde::Parts parts(patience());
  parts.start("nexowm", true);
  // The others ask it for their places.
  constexpr auto kStep = std::chrono::milliseconds(20);
  constexpr int kMostSteps = 250;
  for (int i = 0; i < kMostSteps && x.ok() && !has_window_manager(x); ++i) std::this_thread::sleep_for(kStep);
  // Windows look whether there is a compositor when they are made. Not for long:
  // it ends by itself on servers that lack what it needs.
  parts.start("nexo-compositor", false);
  constexpr int kStepsForLook = 50;
  for (int i = 0; i < kStepsForLook && x.ok() && !has_compositor(x); ++i) std::this_thread::sleep_for(kStep);
  // The settings first, as the rest shows them.
  for (const char *part : {"nexo-settingsd", "nexo-clipboard", "nexo-desktop", "nexo-taskbar", "nexo-notify", "nexo-lock-watch",
                           "nexo-polkit-agent", "nexo-pads"})
    parts.start(part, false);
  autostart();
  const int result = run_until_end(parts, x);
  parts.stop();
  return result;
}
