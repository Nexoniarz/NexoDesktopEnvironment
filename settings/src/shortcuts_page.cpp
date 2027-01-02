// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The keys that do something everywhere. NexoWM has them, in its settings file.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>
#include <X11/keysym.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

#include "entries.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr const char *kSection = "keys", *kNothing = "none";

struct Action {
  std::string id, label;
};

std::vector<Action> actions() {
  std::vector<Action> out{{"start", _("Start screen")},
                          {"quick-settings", _("Quick settings")},
                          {"terminal", _("Terminal")},
                          {"exec:nexo-lock", _("Lock the screen")},
                          {"exec:nexo-monitor", _("Task manager")},
                          {"exec:nexo-clipboard --history", _("What was copied before")},
                          {"exec:nexo-screenshot", _("Take a picture of the screen, and draw on it")},
                          {"exec:nexo-screenshot --screen", _("Picture of the screen")},
                          {"exec:nexo-screenshot --window", _("Picture of the window")},
                          {"exec:nexo-screenshot --area", _("Picture of a part of the screen")},
                          {"switch-windows", _("Next window")},
                          {"switch-windows-back", _("Previous window")},
                          {"close", _("Close the window")},
                          {"menu", _("Menu of the window")},
                          {"move", _("Move the window with the arrow keys")},
                          {"resize", _("Resize the window with the arrow keys")},
                          {"minimize", _("Minimize the window")},
                          {"maximize", _("Maximize the window")},
                          {"fullscreen", _("Window on the whole screen")},
                          {"tile-left", _("Window on the left half")},
                          {"tile-right", _("Window on the right half")},
                          {"tile-up", _("Window on the upper half")},
                          {"tile-down", _("Window on the lower half")},
                          {"above", _("Window above all others")},
                          {"show-desktop", _("Show the desktop")},
                          {"workspace-previous", _("Previous workspace")},
                          {"workspace-next", _("Next workspace")},
                          {"move-to-workspace-previous", _("Move the window to the previous workspace")},
                          {"move-to-workspace-next", _("Move the window to the next workspace")}};
  constexpr int kWorkspaces = 4;
  for (int i = 1; i <= kWorkspaces; ++i) out.push_back({"workspace-" + std::to_string(i), nde::format(_("Workspace %d"), i)});
  for (int i = 1; i <= kWorkspaces; ++i)
    out.push_back({"move-to-workspace-" + std::to_string(i), nde::format(_("Move the window to workspace %d"), i)});
  return out;
}

bool is_modifier(int key) { return (key >= XK_Shift_L && key <= XK_Hyper_R) || key == XK_ISO_Level3_Shift || key == XK_Num_Lock; }

// Those that may be alone, as nobody types with them.
bool is_special(int key) {
  constexpr int kMediaKeys = 0x1008FF00, kLastMediaKey = 0x1008FFFF;
  return (key >= XK_F1 && key <= XK_F35) || key == XK_Print || key == XK_Pause || (key >= kMediaKeys && key <= kLastMediaKey);
}

// "Super+Shift+S" as NexoWM reads it; empty if it can't be one.
std::string pressed_keys() {
  const int key = Ntk::event_key(), state = Ntk::event_state();
  const char *name = XKeysymToString(static_cast<KeySym>(key));
  if (!name || !*name) return {};
  const bool held = (state & (NTK_CTRL | NTK_ALT | NTK_META)) != 0;
  if (!held && !is_special(key)) return {};
  std::string out;
  if (state & NTK_META) out += "Super+";
  if (state & NTK_CTRL) out += "Ctrl+";
  if (state & NTK_ALT) out += "Alt+";
  if (state & NTK_SHIFT) out += "Shift+";
  std::string letter = name;
  if (letter.size() == 1 && letter[0] >= 'a' && letter[0] <= 'z') letter[0] = static_cast<char>(letter[0] - 'a' + 'A');
  return out + letter;
}

}  // namespace

void SettingsWindow::save_keys(const std::vector<std::pair<std::string, std::string>> &changes) {
  for (const auto &[keys, action] : changes)
    if (!nde::save_key(nde::config_file("nexowm.conf"), kSection, keys, action)) {
      page_trouble_ = _("The settings of the window manager can't be saved.");
      return refresh();
    }
  reload_manager();
  ask_for_page();
}

void SettingsWindow::catch_keys(const std::string &action) {
  page_trouble_.clear();
  // Or the window manager would do what the old keys say.
  if (XGrabKeyboard(n_display, n_xid(this), True, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess) {
    page_trouble_ = _("Another program has the keyboard now.");
    return refresh();
  }
  keys_for_ = action;
  Ntk::focus(this);  // a button would take some keys for itself
  refresh();
}

void SettingsWindow::stop_catching() {
  if (keys_for_.empty()) return;
  keys_for_.clear();
  XUngrabKeyboard(n_display, CurrentTime);
  XFlush(n_display);
}

void SettingsWindow::catch_event() {
  const int key = Ntk::event_key();
  if (is_modifier(key)) return;
  const bool alone = (Ntk::event_state() & (NTK_CTRL | NTK_ALT | NTK_META | NTK_SHIFT)) == 0;
  const std::string action = keys_for_;
  if (alone && key == XK_Escape) {
    stop_catching();
    return refresh();
  }
  const bool take_away = alone && (key == XK_BackSpace || key == XK_Delete);
  const std::string wanted = take_away ? std::string() : pressed_keys();
  if (!take_away && wanted.empty()) {
    page_trouble_ = _("Hold Super, Ctrl or Alt with it, or letters could no longer be typed.");
    return refresh();
  }
  stop_catching();
  std::vector<std::pair<std::string, std::string>> changes;
  for (const auto &[keys, does] : keys_.value_or(KeyLines()))
    if (does == action && keys != wanted) changes.emplace_back(keys, kNothing);
  if (!take_away) changes.emplace_back(wanted, action);
  save_keys(changes);
}

void SettingsWindow::add_shortcut(const std::string &label, const std::string &action) {
  std::string keys;
  for (const auto &[one, does] : *keys_)
    if (does == action) keys += (keys.empty() ? "" : ",  ") + one;
  const bool waits = keys_for_ == action;
  const int width = room() / 2;
  auto *name = new N_Box(left(), y_, room() - width - kGap, kKey);
  name->copy_label(label.c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  auto *key = new N_Button(left() + room() - width, y_, width, kKey);
  // TRANSLATORS: shown while the program waits for the new keys of a shortcut
  key->copy_label(waits ? _("Press the keys…") : keys.empty() ? "–" : nde::printable(keys).c_str());
  key->copy_tooltip(label.c_str());
  key->on([this, action] {
    const bool again = keys_for_ == action;
    stop_catching();
    if (again) refresh();
    else catch_keys(action);
  });
  y_ += kKey + kGap / 2;
}

void SettingsWindow::fill_shortcuts() {
  add_title(_("Shortcuts"));
  if (window_manager_name() != "NexoWM") return add_text(_("These settings are for NexoWM, but another window manager runs."));
  if (!keys_) return add_text(asked_ ? _("One moment…") : _("The program nexowm doesn't answer."));
  add_text(_("Press a key on the right, and then the new keys. Escape leaves all as it is, Backspace takes them away."));
  if (!page_trouble_.empty()) add_text(page_trouble_);
  const std::vector<Action> all = actions();
  for (const Action &action : all) add_shortcut(action.label, action.id);

  constexpr std::string_view kCommand = "exec:";
  add_heading(_("Commands of your own"));
  std::vector<std::string> own;
  for (const auto &[keys, does] : *keys_)
    if (does.starts_with(kCommand) && std::ranges::find(all, does, &Action::id) == all.end() && std::ranges::find(own, does) == own.end())
      own.push_back(does);
  if (keys_for_.starts_with(kCommand) && std::ranges::find(all, keys_for_, &Action::id) == all.end() &&
      std::ranges::find(own, keys_for_) == own.end())
    own.push_back(keys_for_);  // it has no keys yet
  for (const std::string &command : own) add_shortcut(nde::printable(command.substr(kCommand.size())), command);
  const int width = room() - 170 - kGap;
  const auto take = [this, kCommand] {
    const std::string command = command_typed_.text;
    if (command.find_first_not_of(' ') == std::string::npos) return;
    command_typed_ = {};
    stop_catching();
    catch_keys(std::string(kCommand) + command);
  };
  add_field(command_typed_, width, take);
  add_key(_("Choose its keys"), left() + width + kGap)->on(take);
  y_ += kKey + 2 * kGap;
  add_key(_("All as at first"), left())->on([this] { reset_keys(); });
  y_ += kKey + kGap;
}

void SettingsWindow::reset_keys() {
  stop_catching();
  const auto file = nde::config_file("nexowm.conf");
  std::ifstream in(file, std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(in), {}};
  in.close();
  page_trouble_.clear();
  for (const auto &[keys, action] : keys_section(text))
    if (!nde::save_key(file, kSection, keys, std::nullopt)) page_trouble_ = _("The settings of the window manager can't be saved.");
  reload_manager();
  ask_for_page();
}

}  // namespace nexo
