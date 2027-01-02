// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "child.hpp"

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if __has_include(<pty.h>)
#include <pty.h>
#elif __has_include(<util.h>)
#include <util.h>
#else
#include <libutil.h>
#endif

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <system_error>

extern char **environ;

namespace nexo {

namespace {

winsize window_size(Child::Size size) {
  winsize out{};
  const auto fit = [](int n) { return static_cast<unsigned short>(n < 0 ? 0 : n > 0xffff ? 0xffff : n); };
  out.ws_col = fit(size.columns);
  out.ws_row = fit(size.rows);
  out.ws_xpixel = fit(size.width);
  out.ws_ypixel = fit(size.height);
  return out;
}

// The environment of the program. What tells about another terminal goes.
std::vector<std::string> environment() {
  std::vector<std::string> out;
  for (char **entry = environ; *entry; ++entry) {
    const std::string_view text = *entry;
    bool keep = true;
    for (const std::string_view name : {"TERM=", "COLORTERM=", "TERM_PROGRAM=", "TERM_PROGRAM_VERSION=", "COLUMNS=",
                                        "LINES=", "WINDOWID=", "VTE_VERSION=", "TERMCAP="})
      if (text.starts_with(name)) keep = false;
    if (keep) out.emplace_back(text);
  }
  out.emplace_back("TERM=xterm-256color");
  out.emplace_back("COLORTERM=truecolor");
  out.emplace_back("TERM_PROGRAM=NexoTerminal");
  out.emplace_back("TERM_PROGRAM_VERSION=" NEXO_TERMINAL_VERSION);
  return out;
}

std::vector<char *> pointers(std::vector<std::string> &texts) {
  std::vector<char *> out;
  for (std::string &text : texts) out.push_back(text.data());
  out.push_back(nullptr);
  return out;
}

// After fork, in a program with threads: only calls that are safe there.
[[noreturn]] void become(const char *program, char *const *command, char **variables, const char *folder) {
  constexpr int kMostFiles = 1024, kNotRun = 127;
  for (int fd = STDERR_FILENO + 1; fd < kMostFiles; ++fd) close(fd);
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, nullptr);
  for (const int number : {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGCHLD}) signal(number, SIG_DFL);
  if (*folder && chdir(folder) != 0) {
    // The user sees where the shell is.
  }
  environ = variables;
  execvp(program, command);
  const char *const why = strerror(errno);
  for (const char *part : {"nexo-terminal: ", program, ": ", why, "\r\n"})
    if (write(STDERR_FILENO, part, strlen(part)) < 0) break;
  _exit(kNotRun);
}

void set_flags(int fd) {
  const int flags = fcntl(fd, F_GETFL);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
    throw std::system_error(errno, std::generic_category(), "cannot set up a file");
}

}  // namespace

struct Child::Pipe {
  Pipe() {
    if (pipe(ends.data()) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
    for (const int fd : ends) set_flags(fd);
  }
  ~Pipe() {
    for (const int fd : ends) close(fd);
  }
  Pipe(const Pipe &) = delete;
  Pipe &operator=(const Pipe &) = delete;
  // A full pipe wakes just as well, so a failure doesn't matter.
  void say(char what) const { [[maybe_unused]] const ssize_t written = write(ends[1], &what, 1); }

  std::array<int, 2> ends{-1, -1};
};

namespace {
constexpr char kWrite = 'w', kStop = 's', kEnded = 'e';
}

Child::Child(const Command &command, const std::string &folder, Size size,
             std::function<void(std::string_view)> got, std::function<void()> ended)
    : wake_(std::make_shared<Pipe>()), got_(std::move(got)), ended_(std::move(ended)) {
  if (command.words.empty()) throw std::invalid_argument("no command");
  const std::string program = command.words[0];
  std::vector<std::string> words = command.words, variables = environment();
  if (command.login) words[0] = "-" + program.substr(program.rfind('/') + 1);
  const std::vector<char *> argv = pointers(words);
  std::vector<char *> envp = pointers(variables);
  winsize window = window_size(size);
  termios settings{};
  settings.c_iflag = ICRNL | IXON | IXANY | IMAXBEL | BRKINT;
#ifdef IUTF8
  settings.c_iflag |= IUTF8;  // so the system deletes whole letters
#endif
  settings.c_oflag = OPOST | ONLCR;
  settings.c_cflag = CREAD | CS8 | HUPCL;
  settings.c_lflag = ICANON | ISIG | IEXTEN | ECHO | ECHOE | ECHOK | ECHOKE | ECHOCTL;
  cfsetispeed(&settings, B38400);
  cfsetospeed(&settings, B38400);
  const auto key = [&settings](int which, int code) { settings.c_cc[which] = static_cast<cc_t>(code); };
  key(VINTR, 3);
  key(VQUIT, 28);
  key(VERASE, 127);
  key(VKILL, 21);
  key(VEOF, 4);
  key(VSTART, 17);
  key(VSTOP, 19);
  key(VSUSP, 26);
  key(VREPRINT, 18);
  key(VWERASE, 23);
  key(VLNEXT, 22);
  key(VDISCARD, 15);
  key(VMIN, 1);
  key(VTIME, 0);
  is_shell_ = command.words.size() == 1 && command.words[0] == shell();
  pid_ = forkpty(&terminal_, nullptr, &settings, &window);
  if (pid_ < 0) throw std::system_error(errno, std::generic_category(), "cannot open a terminal");
  if (pid_ == 0) become(program.c_str(), argv.data(), envp.data(), folder.c_str());
  try {
    set_flags(terminal_);
    // Waits for the end: programs in the background may keep the terminal open.
    std::thread([pid = pid_, wake = wake_] {
      int status = 0;
      while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
      }
      wake->say(kEnded);
    }).detach();
    thread_ = std::thread([this] { run(); });
  } catch (...) {
    close(terminal_);
    throw;
  }
}

Child::~Child() {
  wake_->say(kStop);
  thread_.join();
  // The system tells the programs that their terminal has gone (SIGHUP).
  close(terminal_);
}

void Child::send(std::string_view bytes) {
  if (bytes.empty()) return;
  {
    const std::lock_guard lock(mutex_);
    to_send_ += bytes;
  }
  wake_->say(kWrite);
}

// Returns false if there is still more.
bool Child::write_some() {
  const std::lock_guard lock(mutex_);
  std::size_t done = 0;
  while (done < to_send_.size()) {
    const ssize_t n = write(terminal_, to_send_.data() + done, to_send_.size() - done);
    if (n > 0) {
      done += static_cast<std::size_t>(n);
    } else if (errno != EINTR) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) done = to_send_.size();  // nobody reads it any more
      break;
    }
  }
  to_send_.erase(0, done);
  return to_send_.empty();
}

void Child::run() {
  constexpr std::size_t kPart = std::size_t{128} << 10;
  std::vector<char> buffer(kPart);
  bool all_sent = true, ended = false;
  while (true) {
    std::array<pollfd, 2> files{{{terminal_, static_cast<short>(POLLIN | (all_sent ? 0 : POLLOUT)), 0},
                                 {wake_->ends[0], POLLIN, 0}}};
    if (poll(files.data(), files.size(), ended ? 0 : -1) < 0 && errno != EINTR) break;
    std::array<char, 64> words{};
    ssize_t count = 0;
    while ((count = read(wake_->ends[0], words.data(), words.size())) > 0)
      for (ssize_t i = 0; i < count; ++i) {
        const char word = words[static_cast<std::size_t>(i)];
        if (word == kStop) return;
        if (word == kEnded) ended = true;
      }
    all_sent = write_some();
    std::size_t have = 0;
    bool closed = false;
    // The system gives at most a few kilobytes at once: together they are drawn once.
    while (have < buffer.size()) {
      const ssize_t n = read(terminal_, buffer.data() + have, buffer.size() - have);
      if (n > 0) {
        have += static_cast<std::size_t>(n);
        continue;
      }
      if (n < 0 && errno == EINTR) continue;
      closed = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
      break;
    }
    if (have > 0) got_({buffer.data(), have});
    if (closed || (ended && have == 0)) break;
  }
  ended_();
}

void Child::resize(Size size) {
  const winsize window = window_size(size);
  ioctl(terminal_, TIOCSWINSZ, &window);  // a failure leaves the program with its old size
}

bool Child::busy() const {
  const pid_t front = tcgetpgrp(terminal_);
  return front > 0 && front != pid_;
}

std::string Child::folder() const {
  // Linux and NetBSD; elsewhere shells tell it themselves (OSC 7).
  std::array<char, 4096> path{};
  const std::string link = "/proc/" + std::to_string(pid_) + "/cwd";
  const ssize_t length = readlink(link.c_str(), path.data(), path.size() - 1);
  return length > 0 ? std::string(path.data(), static_cast<std::size_t>(length)) : std::string();
}

std::string shell() {
  if (const char *own = std::getenv("SHELL"); own && access(own, X_OK) == 0) return own;
  if (const passwd *user = getpwuid(getuid()); user && user->pw_shell && *user->pw_shell) return user->pw_shell;
  return "/bin/sh";
}

}  // namespace nexo
