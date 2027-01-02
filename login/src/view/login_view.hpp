// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What people see before they are in, for the login screen and the locked one:
// who is there, and then one of them with the field for the password. It knows
// nothing about users or passwords; it shows what PAM asks, and passes answers on.
#pragma once

#include <NTK/N_Group.H>

#include <NTK/platform_types.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "channel.hpp"
#include "colours.hpp"
#include "wallpaper.hpp"

class N_Box;
class N_Button;
class N_Input;

namespace nexo {

struct Account {
  std::string name, shown;
  std::string look;                            // see look_of_settings()
  std::string session;                         // the one of the last time
  std::string picture;                         // a file, or ""
  std::string wallpaper;                       // the same; none: the pattern of the look
};
struct Session {
  std::string id, name;
};
struct PowerKey {
  std::string name;
  std::function<void()> press;
};

// What is behind everything: a picture, made ready for words on it, or one colour.
struct Backing {
  const nde::Wallpaper *picture = nullptr;
  int x = 0, y = 0;     // of the picture
  unsigned colour = 0;  // also for words on the colour of the text
  void draw(int at_x, int at_y, int w, int h) const;
};

class LoginView : public N_Group {
 public:
  struct Handlers {
    std::function<void(const std::string &name)> login;
    std::function<void(const std::string &text)> answer;
    std::function<void()> cancel;
    std::function<void(const std::string &session)> let_in;
    std::function<void()> switch_user{};  // on a locked screen; none: nobody else can log in
  };
  struct Place {
    int x, y, w, h;  // the monitor for the keys; the ground is on all of them
  };

  // With `locked` there is one account, and nobody else to choose.
  LoginView(int w, int h, Place place, Handlers handlers, bool locked);
  ~LoginView() override;

  // `last` is the name of the one who gets the keyboard first.
  void set_people(std::vector<Account> accounts, std::vector<Session> sessions, const std::string &last);
  void set_power(std::vector<PowerKey> keys);
  void set_place(int w, int h, Place place);
  void hear(const Message &message);  // from the side that knows PAM
  void say(const std::string &text);  // on the page of the one who logs in
  void show_curtain();                // the page with the time

  int handle(int event) override;

 protected:
  void draw() override;

 private:
  enum class Page { Nothing, Curtain, People, Password };
  enum class Panel { Closed, Power, Access };

  void show_page(Page page);
  void fill();
  void prepare_pictures();
  void draw_curtain(int x, int y) const;
  void open_curtain();
  void lift();               // the curtain, a little more
  void stop_lifting();
  void curtain_later();      // when nobody does anything
  void fill_people();
  void fill_password();
  void fill_corners();
  void add_panel(int x, int below, const std::vector<PowerKey> &keys);
  void choose(std::size_t account);
  void go_back();
  void send();       // what is in the field
  void ask(const std::string &prompt, bool secret);
  void wait();       // the field is for later
  void add_switch_key(int x, int y);
  void take_look();  // of the chosen account
  N_Box *add_text(int x, int y, int w, int h, const std::string &text, int size, bool bold = false);
  void show_caps();
  static void on_minute(void *self);
  static void on_curtain(void *self);
  static void on_lift(void *self);
  int s(int pixels) const { return large_ ? pixels * 5 / 4 : pixels; }

  Place place_;
  const Handlers handlers_;
  const bool locked_;
  std::vector<Account> accounts_;
  std::vector<Session> sessions_;
  std::vector<PowerKey> power_;
  std::size_t chosen_ = 0;
  std::string session_;
  Page page_ = Page::Nothing;
  Panel panel_ = Panel::Closed;
  bool options_ = false;            // the sessions are shown
  bool large_ = false, contrast_ = false;
  bool asked_ = false;              // PAM wanted to know something since the last login
  bool waiting_ = true, plain_ = false;
  std::string prompt_, message_;
  bool accepted_ = false;           // the session comes: no curtain any more
  bool blurred_ = true;
  nde::WallpaperStyle style_;       // wanted, and the one that the pictures are of:
  std::optional<std::pair<nde::WallpaperStyle, bool>> made_;
  int made_w_ = 0, made_h_ = 0;
  std::unique_ptr<nde::Wallpaper> wallpaper_, soft_;
  Backing backing_;
  N_Offscreen lifted_{};            // the curtain while it goes up
  std::chrono::steady_clock::time_point lifting_since_;
  nde::Hue ground_ = nde::Hue::Blue;
  unsigned text_ = 0;               // the colour of what is on the ground
  N_Input *field_ = nullptr;
  N_Button *go_ = nullptr;
  N_Box *told_ = nullptr, *caps_ = nullptr;
};

}  // namespace nexo
