// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "savers.hpp"

#include <NTK/N_Double_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

#include "scenes.hpp"

namespace nde {

namespace {

// XScreenSaver's programs take the window in this way, and older ones from the environment.
pid_t start_in(const std::filesystem::path &program, unsigned long window) {
  const std::string number = std::to_string(window);
  std::fflush(nullptr);
  const pid_t child = fork();
  if (child != 0) return child;
  setsid();  // so that what it starts ends with it
  for (const int signal_number : {SIGHUP, SIGINT, SIGTERM, SIGPIPE, SIGCHLD}) signal(signal_number, SIG_DFL);  // the locked screen ignores some
  setenv("XSCREENSAVER_WINDOW", number.c_str(), 1);
  execl(program.c_str(), program.c_str(), "-window-id", number.c_str(), nullptr);
  std::fprintf(stderr, "nexo-screensaver: cannot start %s\n", program.c_str());
  _exit(127);
}

void stop(pid_t child) {
  if (child <= 0) return;
  kill(-child, SIGTERM);
  kill(child, SIGTERM);  // it may not have had the time for setsid()
  constexpr int kTries = 50;
  constexpr useconds_t kWait = 10000;  // microseconds
  for (int i = 0; i < kTries; ++i) {
    const pid_t ended = waitpid(child, nullptr, WNOHANG);
    if (ended == child || (ended < 0 && errno != EINTR)) return;
    usleep(kWait);
  }
  kill(-child, SIGKILL);
  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
}

}  // namespace

class SaverWindow : public N_Double_Window {
 public:
  SaverWindow(int x, int y, int w, int h, const Saver &saver, const std::filesystem::path &pictures, bool own)
      : N_Double_Window(x, y, w, h), saver_(saver) {
    end();
    color(NTK_BLACK);
    if (own) {
      set_override();
      xclass("nexo-screensaver");
      copy_label("nexo-screensaver");
    }
    if (saver_.program.empty()) scene_ = make_scene(saver_.id, pictures);
  }
  ~SaverWindow() override {
    Ntk::remove_timeout(on_time, this);
    stop(child_);
  }

  void begin_show() {
    if (scene_) scene_->prepare(0, w(), h());
    show();
    cursor(NTK_CURSOR_NONE);
    if (scene_) return Ntk::add_timeout(scene_->pause(), on_time, this);
    wait_for_expose();
    XSync(n_display, False);  // the program comes over another connection
    child_ = start_in(saver_.program, n_xid(this));
  }

 protected:
  void draw() override {
    if (scene_) scene_->draw(seconds(), 0, 0, w(), h());
    else if (child_ <= 0) n_rectf(0, 0, w(), h(), NTK_BLACK);  // later it would be over what the program draws
  }

 private:
  double seconds() const {
    constexpr double kBegin = 20;  // where things are on their way already
    return kBegin + std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
  }
  static void on_time(void *self) {
    auto *window = static_cast<SaverWindow *>(self);
    window->scene_->prepare(window->seconds(), window->w(), window->h());
    window->redraw();
    Ntk::repeat_timeout(window->scene_->pause(), on_time, self);
  }

  const Saver saver_;
  std::unique_ptr<Scene> scene_;
  const std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
  pid_t child_ = -1;
};

Savers::Savers() = default;
Savers::~Savers() { hide(); }

N_Window *Savers::first() const { return windows_.empty() ? nullptr : windows_.front().get(); }

void Savers::show(const Saver &saver, const std::filesystem::path &pictures, N_Window *inside) {
  hide();
  moved_ = false;
  N_Group *const before = N_Group::current();
  N_Group::current(nullptr);
  for (int i = 0; i < Ntk::screen_count(); ++i) {
    int x = 0, y = 0, w = 0, h = 0;
    Ntk::screen_xywh(x, y, w, h, i);
    const bool again = std::ranges::any_of(windows_, [&](const auto &one) { return one->x_root() == x && one->y_root() == y; });
    if (again) continue;  // two monitors that show the same
    if (inside) windows_.push_back(std::make_unique<SaverWindow>(x - inside->x(), y - inside->y(), w, h, saver, pictures, false));
    else windows_.push_back(std::make_unique<SaverWindow>(x, y, w, h, saver, pictures, true));
    if (inside) inside->add(windows_.back().get());
    windows_.back()->begin_show();
  }
  N_Group::current(before);
}

void Savers::hide() {
  for (const auto &window : windows_) {
    N_Group *const inside = window->parent();
    window->hide();
    if (!inside) continue;
    inside->remove(window.get());
    inside->redraw();
  }
  windows_.clear();
}

bool Savers::is_somebody(int event) {
  switch (event) {
    case NTK_PUSH:
    case NTK_MOUSEWHEEL:
    case NTK_KEYBOARD:
    case NTK_SHORTCUT: return true;
    case NTK_ENTER:
    case NTK_MOVE:
    case NTK_DRAG: break;
    default: return false;
  }
  constexpr int kFar = 10;  // pixels; a table that shakes isn't somebody
  const int x = Ntk::event_x_root(), y = Ntk::event_y_root();
  if (!std::exchange(moved_, true)) {
    from_x_ = x;
    from_y_ = y;
  }
  return std::max(std::abs(x - from_x_), std::abs(y - from_y_)) > kFar;
}

}  // namespace nde
