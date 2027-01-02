// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Controllers in the desktop: as a mouse, with a keyboard on the screen, and
// for the overlay with the settings. Games hear them as without it.
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <unistd.h>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "command.hpp"
#include "fake_input.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "notify.hpp"
#include "pad_control.hpp"
#include "pad_devices.hpp"
#include "pad_words.hpp"
#include "apps.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "screen_keyboard.hpp"
#include "settings_client.hpp"
#include "text.hpp"

namespace nde {

namespace {

bool running = true;

class Pads {
 public:
  Pads()
      : keyboard_(input_, [this](bool on) { control_.show_keyboard(on); take_devices(); }),
        control_(settings_, {.move = [this](int x, int y) { input_.move(x, y); },
                             .button = [this](int button, bool down) { input_.button(button, down); },
                             .keys = [this](const std::string &keys, bool down) { input_.keys(keys, down); },
                             .run = [](const std::string &command) { run(command); },
                             .toggle_keyboard = [this] { keyboard_.toggle(); },
                             .toggle_overlay = [this] { toggle_overlay(); },
                             .mouse_changed = [this](const std::string &pad, bool on) { mouse_changed(pad, on); },
                             .type = [this](PadKey key) { keyboard_.press(key); }}),
        devices_({.changed = [this] { look(); },
                  .heard = [this](const PadInfo &pad, const PadEvent &event) { hear(pad, event); }}) {
    settings_.load(config_file("pads.conf"));
    ready_ = true;
    look();
    if (!input_.ok()) std::fputs("nexo-pads: the X server lacks XTest, so nothing can be pressed\n", stderr);
  }
  ~Pads() { Ntk::remove_timeout(on_tick, this); }
  Pads(const Pads &) = delete;
  Pads &operator=(const Pads &) = delete;

  void take(PadWord word) {
    switch (word) {
      case PadWord::Keyboard: keyboard_.toggle(); break;
      case PadWord::Mouse: control_.toggle_mouse(); break;
      case PadWord::Overlay: toggle_overlay(); break;
      case PadWord::Reload: settings_.load(config_file("pads.conf")); break;
    }
  }

 private:
  // Then whoever holds the controller may not be the user: nothing is started for them.
  static bool locked() {
    const std::string name = "_NEXO_LOCK_S" + std::to_string(DefaultScreen(n_display));
    return XGetSelectionOwner(n_display, XInternAtom(n_display, name.c_str(), False)) != None;
  }

  static void run(const std::string &command) {
    if (locked()) return;
    const std::vector<std::string> words = split_command(command, App(), {}, {});
    if (words.empty()) return;
    if (const int error = launch(words, "")) std::fprintf(stderr, "nexo-pads: cannot start %s: %s\n", words[0].c_str(), std::strerror(error));
  }

  void look() {
    if (!ready_) return;
    std::vector<PadInfo> now = devices_.all();
    for (const PadInfo &pad : known_)
      if (std::ranges::find(now, pad) == now.end()) control_.gone(pad.id);
    const std::vector<PadInfo> before = std::exchange(known_, now);
    for (const PadInfo &pad : now)
      if (std::ranges::find(before, pad) == before.end()) control_.came(pad.id);
    take_devices();
  }

  void hear(const PadInfo &pad, const PadEvent &event) {
    control_.hear(pad.id, event, PadControl::Clock::now());
    stay_awake();
    if (control_.busy() && !Ntk::has_timeout(on_tick, this)) Ntk::add_timeout(kTick, on_tick, this);
  }

  // The X server doesn't know that somebody plays: the screen would be locked.
  void stay_awake() {
    constexpr auto kSeldom = std::chrono::seconds(10);
    const auto now = PadControl::Clock::now();
    if (awake_ && now - *awake_ < kSeldom) return;
    awake_ = now;
    input_.move(0, 0);
  }

  static void on_tick(void *data) {
    auto *self = static_cast<Pads *>(data);
    self->control_.tick(PadControl::Clock::now());
    if (self->control_.busy()) Ntk::repeat_timeout(kTick, on_tick, data);
  }

  // Ours alone while they are for the desktop.
  void take_devices() {
    if (!ready_) return;
    for (const PadInfo &pad : known_) devices_.grab(pad.id, overlay_ || keyboard_.shown() || control_.is_mouse(pad.id));
  }

  void mouse_changed(const std::string &id, bool on) {
    take_devices();
    const auto pad = std::ranges::find(known_, id, &PadInfo::id);
    if (pad == known_.end()) return;
    const std::string name = printable(pad->name);
    notify(on ? nde::format(_("%s is a mouse now"), name) : nde::format(_("%s is for games again"), name),
           on ? _("Press Home twice to go back.") : "", "input-gaming");
  }

  void toggle_overlay() {
    if (overlay_) {
      overlay_.reset();  // ends it
      overlay_ended();
      return;
    }
    if (locked()) return;
    keyboard_.hide();
    std::vector<std::string> command{"nexo-settings", "--overlay"};
    if (!known_.empty())  // for the names of its keys
      command.push_back("--controller=" + std::string(std::ranges::find(kPadKinds, known_.front().kind, [](const auto &one) { return one.first; })->second));
    overlay_ = std::make_unique<Command>(command, nullptr, [this](const Command::Result &result) {
      const auto old = std::move(overlay_);
      if (!result.worked && !result.errors.empty()) std::fprintf(stderr, "nexo-pads: the overlay: %s\n", result.errors.c_str());
      overlay_ended();
    });
    control_.show_overlay(true);
    take_devices();
  }
  void overlay_ended() {
    control_.show_overlay(false);
    take_devices();
  }

  static constexpr double kTick = 1.0 / 125;  // as often as a usual mouse

  bool ready_ = false;  // the devices may already tell while they are made
  PadSettings settings_;
  FakeInput input_;
  ScreenKeyboard keyboard_;
  PadControl control_;
  std::vector<PadInfo> known_;
  std::unique_ptr<Command> overlay_;
  std::optional<PadControl::Clock::time_point> awake_;
  PadDevices devices_;  // last: it tells the others
};

Pads *the_pads = nullptr;
Window the_window = None;

int look_at(void *data, void *) {
  const XEvent &event = *static_cast<const XEvent *>(data);
  if (event.xany.window != the_window) return 0;
  if (event.type == SelectionClear) running = false;  // another one took over
  if (event.type == ClientMessage && the_pads) the_pads->take(static_cast<PadWord>(event.xclient.data.l[0]));
  return 1;
}

// The overlay can end the session, which listens to its own children alone: it is told that
// we are one, and it is ours.
void speak_for_session() {
  const char *session = std::getenv("NEXO_SESSION_PID");
  if (session && session == std::to_string(getppid())) setenv("NEXO_SESSION_HELPER", std::to_string(getpid()).c_str(), 1);
  else unsetenv("NEXO_SESSION_HELPER");
}

// The one whom tell_pads() finds.
bool be_the_one() {
  const Atom name = XInternAtom(n_display, "_NEXO_PADS", False);
  the_window = XCreateSimpleWindow(n_display, DefaultRootWindow(n_display), -1, -1, 1, 1, 0, 0, 0);
  XSetSelectionOwner(n_display, name, the_window, CurrentTime);
  Ntk::add_system_handler(look_at, nullptr);
  return XGetSelectionOwner(n_display, name) == the_window;
}

}  // namespace

}  // namespace nde

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  std::optional<nde::PadWord> word;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-pads %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-pads [OPTION]\n"
                   "Controllers for games in the desktop: as a mouse, and for the overlay with the settings.\n\n"
                   "  --keyboard   show the keyboard on the screen, or hide it\n"
                   "  --mouse      controllers are a mouse, or not any more\n"
                   "  --overlay    show the overlay, or hide it\n"
                   "  --reload     read the settings again\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    for (const auto &[option, meaning] : nde::kPadWords)
      if (arg == option) word = meaning;
    if (!word) {
      std::fprintf(stderr, _("nexo-pads: unknown option \"%s\"\n"), argv[1]);
      return kUsageError;
    }
  }
  n_open_display();
  if (word && nde::tell_pads(*word)) return 0;
  if (!word && XGetSelectionOwner(n_display, XInternAtom(n_display, "_NEXO_PADS", False)) != None) return 0;  // it runs already
  if (!nde::on_quit_signals([] { nde::running = false; }) || !nde::be_the_one()) {
    std::fputs("nexo-pads: cannot set up signals or its selection\n", stderr);
    return 1;
  }
  nde::speak_for_session();
  nde::be_a_part_of_the_session("nexo-pads");
  const nde::SettingsClient look([] {});  // the theme, and its changes
  nde::Pads pads;
  nde::the_pads = &pads;
  if (word) pads.take(*word);
  while (nde::running) Ntk::wait(1e20);
  nde::the_pads = nullptr;
  return 0;
}
