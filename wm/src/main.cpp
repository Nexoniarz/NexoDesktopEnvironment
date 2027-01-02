// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <clocale>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>

#include "config.hpp"
#include "i18n.hpp"
#include "log.hpp"
#include "wm.hpp"

namespace {

// Signals become bytes in a pipe, which the event loop reads: 'q' quit,
// 'r' reload, 'c' a child ended.
int signal_pipe[2] = {-1, -1};

extern "C" void on_signal(int number) {
  const int saved = errno;
  const char what = number == SIGHUP ? 'r' : number == SIGCHLD ? 'c' : 'q';
  // A full pipe means the loop has plenty to wake up for already.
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

void print_help() {
  std::fputs(_("Usage: nexowm [OPTION]...\n"
               "The X11 window manager of the Nexo Desktop Environment.\n\n"
               "  --replace         take over from the running window manager\n"
               "  --config FILE     read FILE instead of the usual settings file\n"
               "  --check-config    report mistakes in the settings file and exit\n"
               "  --print-keys      show which keys do what, and exit\n"
               "  --version         show the version and exit\n"
               "  --help            show this help and exit\n"),
             stdout);
}

int check_config(const std::string &path) {
  const nexowm::ConfigResult result = nexowm::load_config(path);
  for (const std::string &warning : result.warnings) std::printf("%s\n", warning.c_str());
  return result.warnings.empty() ? 0 : 1;
}

// For programs that show or change them.
int print_keys(const std::string &path) {
  for (const auto &[keys, action] : nexowm::load_config(path).config.keys)
    if (action != "none") std::printf("%s = %s\n", keys.c_str(), action.c_str());
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nexowm", NEXOWM_LOCALE_DIR);
  bind_textdomain_codeset("nexowm", "UTF-8");  // what Pango draws
  textdomain("nexowm");

  constexpr int kUsageError = 2;
  bool replace = false, check = false, keys = false;
  std::string config_path = nexowm::default_config_path();
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--replace") replace = true;
    else if (arg == "--check-config") check = true;
    else if (arg == "--print-keys") keys = true;
    else if (arg == "--config" && i + 1 < argc) config_path = argv[++i];
    else if (arg == "--version") {
      std::printf("nexowm %s\n", NEXOWM_VERSION);
      return 0;
    } else if (arg == "--help") {
      print_help();
      return 0;
    } else {
      std::fprintf(stderr, _("nexowm: unknown or incomplete option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }
  if (check) return check_config(config_path);
  if (keys) return print_keys(config_path);

  if (!install_signals()) {
    nexowm::log_line("cannot set up signals");
    return 1;
  }
  try {
    nexowm::X11 x(nullptr);
    nexowm::Wm wm(x, config_path, replace);
    if (!wm.run(signal_pipe[0])) {
      nexowm::log_line("lost the connection to the X server");
      return 1;
    }
  } catch (const std::exception &error) {
    nexowm::log_line(error.what());
    return 1;
  }
  return 0;
}
