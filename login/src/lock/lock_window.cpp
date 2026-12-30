// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "lock_window.hpp"

#include <NTK/N_Double_Window.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "computer_power.hpp"
#include "door.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "login_view.hpp"
#include "look_words.hpp"

namespace nexo {

namespace {

namespace fs = std::filesystem;

class LockWindow;
LockWindow *the_window = nullptr;

class LockWindow : public N_Double_Window {
 public:
  LockWindow(Channel channel, const std::string &user, int ready, bool switch_user)
      : N_Double_Window(0, 0, 100, 100), channel_(std::move(channel)), door_(knock()), ready_(ready), switch_user_(switch_user),
        power_(true, [this] { view_->set_power(power_.keys()); }, [this] { view_->say(_("The system refused to do that.")); }) {
    copy_label(_("Locked"));
    xclass("nexo-lock");
    set_override();  // the window manager has no say in it
    begin();
    view_ = new LoginView(w(), h(), {0, 0, w(), h()},
                          {.login = [this](const std::string &name) { tell(kLogin, name); },
                           .answer = [this](const std::string &text) { tell(kAnswer, text); },
                           .cancel = [this] { tell(kCancel, {}); },
                           .let_in = [](const std::string &) {},  // hear() does it
                           .switch_user = door_.open() ? std::function<void()>([this] { let_another_in(); }) : nullptr},
                          true);
    end();
    callback([](N_Widget *, void *) {});
    the_window = this;
    screens_changed();
    set_user(user);
    Ntk::add_fd(channel_.fd(), NTK_READ, [](int, void *self) { static_cast<LockWindow *>(self)->hear(); }, this);
    if (door_.send(kLocked)) Ntk::add_fd(door_.fd(), NTK_READ, [](int, void *self) { static_cast<LockWindow *>(self)->hear_door(); }, this);
    show();
    wait_for_expose();
    // Windows that come later would be seen: we go above them at once.
    XSelectInput(n_display, DefaultRootWindow(n_display), SubstructureNotifyMask | StructureNotifyMask);
    Ntk::add_system_handler([](void *event, void *) { return the_window ? the_window->look_at(*static_cast<const XEvent *>(event)) : 0; }, nullptr);
    take_all();
  }
  ~LockWindow() override {
    the_window = nullptr;
    Ntk::remove_timeout(on_take, this);
    Ntk::remove_fd(channel_.fd());
    leave_door();
  }

  void screens_changed() {
    int left = 0, top = 0, right = 1, bottom = 1, x = 0, y = 0, w = 0, h = 0;
    for (int i = 0; i < Ntk::screen_count(); ++i) {
      Ntk::screen_xywh(x, y, w, h, i);
      left = std::min(left, x);
      top = std::min(top, y);
      right = std::max(right, x + w);
      bottom = std::max(bottom, y + h);
    }
    resize(left, top, right - left, bottom - top);
    Ntk::screen_xywh(x, y, w, h, 0);
    view_->set_place(right - left, bottom - top, {x - left, y - top, w, h});
  }

  int result() const { return result_; }

 private:
  void set_user(const std::string &user) {
    const passwd *person = getpwnam(user.c_str());
    Account account;
    account.name = user;
    account.shown = person && person->pw_gecos ? person->pw_gecos : "";
    account.shown = account.shown.substr(0, account.shown.find(','));
    if (account.shown.empty()) account.shown = user;
    const fs::path home = person && person->pw_dir ? person->pw_dir : "/";
    for (const fs::path &file : {home / ".face", home / ".face.icon", fs::path("/var/lib/AccountsService/icons") / user}) {
      std::error_code error;
      if (account.picture.empty() && fs::is_regular_file(file, error)) account.picture = file.string();
    }
    const fs::path settings = nde::config_file("settings.conf");
    std::ifstream in(settings);
    account.look = look_of_settings({std::istreambuf_iterator<char>(in), {}});
    nde::WallpaperStyle style;
    nde::read_lines(settings, [&style](std::string_view name, const std::string &value) {
      if (name == "wallpaper") style.picture = value;
      if (name == "wallpaper-fit") style.fit = value;
      if (name == "wallpaper-pattern") style.pattern = nde::pattern_by_name(value).value_or(style.pattern);
      if (name == "wallpaper-colour") style.hue = nde::hue_by_name(value).value_or(style.hue);
    });
    view_->set_wallpaper(std::move(style));
    view_->set_people({std::move(account)}, {}, user);
  }

  void tell(std::string_view kind, const std::string &text) {
    if (!channel_.send(kind, text)) end_with(1);  // then there is a new window, and a new one to ask
  }
  void hear() {
    const auto message = channel_.receive();
    if (!message) return end_with(1);
    if (message->kind == kAccepted) return end_with(kUnlocked);
    view_->hear(*message);
  }
  // From nexo-login, which runs as root: knock() has made sure of that.
  void hear_door() {
    const auto message = door_.receive();
    if (!message) return leave_door();
    if (message->kind == kUnlock) return end_with(kUnlocked);  // the user has given the password at the login screen
    if (message->kind == kRefused) view_->say(_("Nobody else can log in now."));
  }
  void leave_door() {
    if (door_.open()) Ntk::remove_fd(door_.fd());
    door_.close();
  }
  void let_another_in() {
    if (!door_.send(kSwitch)) view_->say(_("Nobody else can log in now."));
  }
  void end_with(int result) {
    result_ = result;
    hide();
  }

  // The keyboard and the mouse, for as long as we are here. A menu that is open
  // somewhere has them, and we can only wait for it to close.
  void take_all() {
    const Window us = n_xid(this);
    XRaiseWindow(n_display, us);
    XSetInputFocus(n_display, us, RevertToParent, CurrentTime);
    if (!keyboard_) keyboard_ = XGrabKeyboard(n_display, us, True, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess;
    constexpr unsigned kEvents = ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask;
    if (!mouse_)
      mouse_ = XGrabPointer(n_display, us, True, kEvents, GrabModeAsync, GrabModeAsync, us, None, CurrentTime) == GrabSuccess;
    if (!keyboard_ || !mouse_) {
      constexpr double kAgain = 0.05;
      Ntk::add_timeout(kAgain, on_take, this);
      return;
    }
    // Not before: others would see what is on the screen when they come here.
    if (std::exchange(switch_user_, false)) let_another_in();
    if (ready_ < 0) return;
    const char done = '1';
    while (write(ready_, &done, 1) < 0 && errno == EINTR) {}
    close(std::exchange(ready_, -1));
  }
  static void on_take(void *self) { static_cast<LockWindow *>(self)->take_all(); }

  int look_at(const XEvent &event) {
    Window other = None;
    if (event.type == MapNotify) other = event.xmap.window;
    else if (event.type == ConfigureNotify) other = event.xconfigure.window;
    if (other == None || other == n_xid(this) || other == DefaultRootWindow(n_display) || n_find(other)) return 0;
    XRaiseWindow(n_display, n_xid(this));
    return 0;
  }

  Channel channel_, door_;
  int ready_;
  bool switch_user_;
  LoginView *view_ = nullptr;
  ComputerPower power_;
  bool keyboard_ = false, mouse_ = false;
  int result_ = 1;
};

}  // namespace

int show_lock_window(Channel channel, const std::string &user, int ready, bool switch_user) {
  n_register_images();
  LockWindow window(std::move(channel), user, ready, switch_user);
  Ntk::add_handler([](int event) {
    if (event == NTK_SCREEN_CONFIGURATION_CHANGED && the_window)
      Ntk::add_timeout(0, [](void *) { if (the_window) the_window->screens_changed(); });
    return 0;
  });
  while (window.shown()) Ntk::wait();
  return window.result();
}

}  // namespace nexo
