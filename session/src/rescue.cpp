// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screen for when the window manager can't be kept running. The session could only end then, and
// with it all that is open; here the user decides. It needs no window manager itself.
#include "rescue.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Relief.H>
#include <NTK/N_SVG_Image.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>

#include "i18n.hpp"
#include "quit_signals.hpp"
#include "rescue_picture.hpp"
#include "settings_client.hpp"

namespace {

constexpr int kFailed = 1;
int result = kFailed;  // of a user who has chosen nothing

// Return presses it as well, not only the space bar: there may be no mouse to use.
class Key : public N_Button {
 public:
  using N_Button::N_Button;
  int handle(int event) override {
    if (event != NTK_KEYBOARD || (Ntk::event_key() != NTK_Enter && Ntk::event_key() != NTK_KP_Enter)) return N_Button::handle(event);
    do_callback();
    return 1;
  }
};

class RescueWindow : public N_Double_Window {
 public:
  RescueWindow() : N_Double_Window(0, 0, 100, 100) {
    copy_label(_("Nexo Desktop Environment"));
    xclass("nexo-rescue");
    set_override();
    color(N_Relief::color(RELIEF_GROUND));
    callback([](N_Widget *, void *) {});  // Escape is no answer
    picture_ = new N_Box(0, 0, 10, 10);
    if (!drawing_.fail()) {
      drawing_.scale(kPictureWidth, kPicture, 1, 1);
      picture_->image(drawing_);
    }
    title_ = add_text(_("The desktop needs a moment"), RELIEF_TYPE_LG, NTK_HELVETICA_BOLD, RELIEF_TEXT);
    text_ = add_text(_("Your programs are still running, and nothing has been closed. Only the part that looks after the windows "
                       "stopped several times, so it isn't started by itself any more."),
                     RELIEF_TYPE_LABEL, NTK_HELVETICA, RELIEF_TEXT);
    hint_ = add_text(_("Trying again is safe. If it doesn't help, log out and in again. Logging out closes all programs, and what "
                       "isn't saved in them is lost."),
                     RELIEF_TYPE_LABEL, NTK_HELVETICA, RELIEF_TEXT_SECONDARY);
    again_ = add_key(_("Try again"), nde::kTryAgain);
    leave_ = add_key(_("Log out"), nde::kLogOut);
    end();
    resizable(nullptr);
    cover_screens();
    show();
    wait_for_expose();
    again_->take_focus();
    take_keyboard();
  }
  ~RescueWindow() override { Ntk::remove_timeout(on_take, this); }

  // All of them, with the text on the first.
  void cover_screens() {
    int left = 0, top = 0, right = 1, bottom = 1, sx = 0, sy = 0, sw = 0, sh = 0;
    for (int i = 0; i < Ntk::screen_count(); ++i) {
      Ntk::screen_xywh(sx, sy, sw, sh, i);
      left = std::min(left, sx);
      top = std::min(top, sy);
      right = std::max(right, sx + sw);
      bottom = std::max(bottom, sy + sh);
    }
    resize(left, top, right - left, bottom - top);
    Ntk::screen_xywh(sx, sy, sw, sh, 0);
    constexpr int kWidest = 560, kEdge = 24, kTitle = 44, kText = 58, kKey = 40, kKeyWidth = 170, kGap = 16;
    const int width = std::min(kWidest, sw - 2 * kEdge), all = kPicture + kTitle + 2 * kText + kKey + 4 * kGap;
    const int x = sx - left + (sw - width) / 2;
    int y = sy - top + std::max((sh - all) / 2, 0);
    picture_->resize(x, y, width, kPicture);
    title_->resize(x, y += kPicture + kGap, width, kTitle);
    text_->resize(x, y += kTitle + kGap, width, kText);
    hint_->resize(x, y += kText, width, kText);
    y += kText + kGap;
    again_->resize(x + width / 2 - kKeyWidth - kGap / 2, y, kKeyWidth, kKey);
    leave_->resize(x + width / 2 + kGap / 2, y, kKeyWidth, kKey);
    redraw();
  }

 private:
  N_Box *add_text(const char *text, Relief_Type type, N_Font font, Relief_Role colour) {
    auto *box = new N_Box(0, 0, 10, 10);
    box->copy_label(text);
    box->align(NTK_ALIGN_CENTER | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
    box->labelsize(N_Relief::type(type).size);
    box->labelfont(font);
    box->labelcolor(N_Relief::color(colour));
    return box;
  }
  N_Button *add_key(const char *text, int answer) {
    auto *key = new Key(0, 0, 10, 10);
    key->copy_label(text);
    key->on([this, answer] {
      result = answer;
      hide();
    });
    return key;
  }

  // Nobody gives it to a window without a window manager. A locked screen or an open menu may have it: later then.
  void take_keyboard() {
    constexpr double kAgain = 0.2;
    const Window us = n_xid(this);
    if (XGrabKeyboard(n_display, us, True, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess)
      return Ntk::add_timeout(kAgain, on_take, this);
    XSetInputFocus(n_display, us, RevertToParent, CurrentTime);
  }
  static void on_take(void *self) { static_cast<RescueWindow *>(self)->take_keyboard(); }

  static constexpr int kPictureWidth = 200, kPicture = 168;
  N_SVG_Image drawing_{nullptr, nde::kBrokenMonitor};
  N_Box *picture_, *title_, *text_, *hint_;
  N_Button *again_, *leave_;
};

RescueWindow *the_window = nullptr;

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");
  constexpr int kUsageError = 2;
  if (argc > 1) {
    if (std::string_view(argv[1]) == "--version") {
      std::printf("nexo-rescue %s\n", NDE_VERSION);
      return 0;
    }
    std::fputs("nexo-rescue: nexo-session starts this, without options\n", stderr);
    return kUsageError;
  }
  n_open_display();
  if (!nde::on_quit_signals([] { the_window->hide(); })) {
    std::fputs("nexo-rescue: cannot set up signals\n", stderr);
    return kFailed;
  }
  const nde::SettingsClient look([] {});  // the theme
  RescueWindow window;
  the_window = &window;
  Ntk::add_handler([](int event) {
    if (event != NTK_SCREEN_CONFIGURATION_CHANGED) return 0;
    the_window->cover_screens();
    return 1;
  });
  nde::run_dialog(window);
  return result;
}
