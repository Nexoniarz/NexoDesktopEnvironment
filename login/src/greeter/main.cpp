// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The login screen. It runs as a user without rights, and only passes on what
// is typed: who may come in is decided on the other end of its channel.
#include <NTK/N_Double_Window.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "channel.hpp"
#include "computer_power.hpp"
#include "i18n.hpp"
#include "login_view.hpp"
#include "quit_signals.hpp"

namespace nexo {

namespace {

bool running = true;

std::vector<std::string> parts_of(const std::string &text) {
  std::vector<std::string> out;
  std::size_t at = 0;
  while (at <= text.size()) {
    const std::size_t end = std::min(text.find(kPart, at), text.size());
    out.push_back(text.substr(at, end - at));
    at = end + 1;
  }
  return out;
}

// The window manager gives windows the keyboard. Its keys are all off, as a
// key that starts a program would do so before anybody is in.
void start_window_manager() {
  const char *program = std::getenv("NEXO_GREETER_WM");
  if (!program || !*program) program = "nexowm";
  const char *folder = std::getenv("NEXO_LOGIN_DATA_DIR");
  const std::string settings = std::string(folder && *folder ? folder : NEXO_LOGIN_DATA_DIR) + "/greeter-wm.conf";
  std::fflush(nullptr);
  const pid_t child = fork();
  if (child == 0) {
    execlp(program, program, "--config", settings.c_str(), nullptr);
    std::fprintf(stderr, "nexo-greeter: cannot start %s: %s\n", program, std::strerror(errno));
    _exit(127);
  }
}

// What the other monitors show: the ground alone.
class Ground : public N_Double_Window {
 public:
  explicit Ground(int number) : N_Double_Window(100, 100) {
    end();
    cover(*this, number);
  }
  static void cover(N_Window &window, int number) {
    int x = 0, y = 0, w = 0, h = 0;
    Ntk::screen_xywh(x, y, w, h, number);
    window.border(0);
    window.screen_num(number);
    window.resize(x, y, w, h);
  }
};

class Greeter {
 public:
  explicit Greeter(Channel channel)
      : channel_(std::move(channel)), window_(100, 100),
        power_(false, [this] { view_->set_power(power_.keys()); }, [this] { view_->say(_("The system refused to do that.")); }) {
    window_.copy_label(_("Log in"));
    window_.xclass("nexo-greeter");
    Ground::cover(window_, 0);
    window_.begin();
    view_ = new LoginView(window_.w(), window_.h(), {0, 0, window_.w(), window_.h()},
                          {.login = [this](const std::string &name) { tell(kLogin, name); },
                           .answer = [this](const std::string &text) { tell(kAnswer, text); },
                           .cancel = [this] { tell(kCancel, {}); },
                           .let_in = [this](const std::string &session) { tell(kBegin, session); }},
                          false);
    window_.end();
    window_.callback([](N_Widget *, void *) {});  // it can't be closed
    Ntk::add_fd(channel_.fd(), NTK_READ, [](int, void *self) { static_cast<Greeter *>(self)->hear(); }, this);
    screens_changed();
    window_.show();
    window_.fullscreen();
  }
  ~Greeter() { Ntk::remove_fd(channel_.fd()); }
  Greeter(const Greeter &) = delete;
  Greeter &operator=(const Greeter &) = delete;

  void screens_changed() {
    grounds_.clear();
    int x = 0, y = 0, w = 0, h = 0;
    Ntk::screen_xywh(x, y, w, h, 0);
    window_.resize(x, y, w, h);
    view_->set_place(w, h, {0, 0, w, h});
    for (int i = 1; i < Ntk::screen_count(); ++i) {
      grounds_.push_back(std::make_unique<Ground>(i));
      grounds_.back()->color(view_->color());
      grounds_.back()->show();
      grounds_.back()->fullscreen();
    }
  }

 private:
  void tell(std::string_view kind, const std::string &text) {
    if (!channel_.send(kind, text)) running = false;
  }
  void hear() {
    const auto message = channel_.receive();
    if (!message) {
      running = false;  // whoever let us show this is gone
      return;
    }
    const std::vector<std::string> parts = message->kind == kUser || message->kind == kSession ? parts_of(message->text) : std::vector<std::string>();
    if (message->kind == kUser && parts.size() == 5) {
      people_.push_back({.name = parts[0], .shown = parts[1], .look = parts[2], .session = parts[3], .picture = parts[4]});
    } else if (message->kind == kSession && parts.size() == 2) {
      sessions_.push_back({parts[0], parts[1]});
    } else if (message->kind == kLast) {
      last_ = message->text;
    } else if (message->kind == kReady) {
      view_->set_people(std::move(people_), std::move(sessions_), last_);
      for (const auto &ground : grounds_) {
        ground->color(view_->color());
        ground->redraw();
      }
    } else {
      view_->hear(*message);
    }
  }

  Channel channel_;
  N_Double_Window window_;
  LoginView *view_ = nullptr;
  std::vector<std::unique_ptr<Ground>> grounds_;
  std::vector<Account> people_;
  std::vector<Session> sessions_;
  std::string last_;
  ComputerPower power_;
};

Greeter *the_greeter = nullptr;

int channel_number() {
  const char *text = std::getenv("NEXO_LOGIN_CHANNEL");
  int out = -1;
  if (!text) return -1;
  const std::string_view digits = text;
  const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), out);
  return error == std::errc() && end == digits.data() + digits.size() && out > STDERR_FILENO && fcntl(out, F_SETFD, FD_CLOEXEC) == 0 ? out : -1;
}

}  // namespace

}  // namespace nexo

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  for (const char *domain : {NDE_TEXT_DOMAIN, "nde"}) {
    bindtextdomain(domain, NEXO_LOCALE_DIR);
    bind_textdomain_codeset(domain, "UTF-8");
  }
  if (argc > 1 && std::string_view(argv[1]) == "--version") {
    std::printf("nexo-greeter %s\n", NEXO_LOGIN_VERSION);
    return 0;
  }
  const int number = nexo::channel_number();
  if (number < 0) {
    std::fputs(_("nexo-greeter: this is the login screen, which nexo-login starts\n"), stderr);
    return 2;
  }
  nexo::start_window_manager();
  n_register_images();
  if (!nde::on_quit_signals([] { nexo::running = false; })) std::fputs("nexo-greeter: cannot set up signals\n", stderr);
  nexo::Greeter greeter{nexo::Channel(number)};
  nexo::the_greeter = &greeter;
  Ntk::add_handler([](int event) {
    if (event == NTK_SCREEN_CONFIGURATION_CHANGED && nexo::the_greeter)
      Ntk::add_timeout(0, [](void *) { if (nexo::the_greeter) nexo::the_greeter->screens_changed(); });
    return 0;
  });
  while (nexo::running && Ntk::wait() >= 0) {}
  nexo::the_greeter = nullptr;
}
