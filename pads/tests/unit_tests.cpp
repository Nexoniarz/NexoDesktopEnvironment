// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "pad.hpp"
#include "pad_control.hpp"
#include "pad_settings.hpp"

using namespace nde;
using std::chrono::milliseconds;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

using Events = std::vector<PadEvent>;
Events press(PadKey key, bool down = true) { return {PadPress{key, down}}; }

void test_kinds() {
  CHECK(pad_kind(0x045e, "x") == PadKind::Xbox && pad_kind(0x054c, "Wireless Controller") == PadKind::PlayStation);
  CHECK(pad_kind(0x057e, "Pro Controller") == PadKind::Nintendo && pad_kind(0x2dc8, "8BitDo Pro 2") == PadKind::Other);
  CHECK(pad_kind(0x0e6f, "PDP X-Box One") == PadKind::Xbox && pad_kind(0, "Sony DualSense clone") == PadKind::PlayStation);
  CHECK(pad_key_label(PadKey::South, PadKind::Xbox) == "A" && pad_key_label(PadKey::South, PadKind::Nintendo) == "B");
  for (const auto &[key, name] : kPadKeys) CHECK(pad_key_by_name(name) == key && name_of(key) == name);
  CHECK(!pad_key_by_name("nonsense") && PadReader::is_pad({0x130, 0x131}) && !PadReader::is_pad({0x120, 0x121, 0x130}));
}

void test_reader() {
  // As the driver xpad has it: triggers from 0 to 255 on Z and RZ, the left key by the name of the upper one.
  PadReader xbox({{0, {-32768, 32767}}, {1, {-32768, 32767}}, {2, {0, 255}}, {3, {-32768, 32767}}, {4, {-32768, 32767}}, {5, {0, 255}}}, true);
  CHECK(xbox.key(0x133, true) == press(PadKey::West) && xbox.key(0x134, false) == press(PadKey::North, false));
  CHECK(xbox.key(0x13c, true) == press(PadKey::Home) && xbox.key(1, true).empty());
  CHECK(xbox.axis(0, 32767) == Events{(PadMove{PadAxis::LeftX, 1.0})} && xbox.axis(1, -32768) == Events{(PadMove{PadAxis::LeftY, -1.0})});
  CHECK(xbox.axis(2, 100).empty() && xbox.axis(2, 200) == press(PadKey::LeftTrigger) && xbox.axis(2, 110).empty());
  CHECK(xbox.axis(2, 0) == press(PadKey::LeftTrigger, false) && xbox.key(0x138, true).empty());
  CHECK(xbox.axis(99, 5).empty());
  PadReader sony({{0, {0, 255}}, {3, {0, 255}}, {4, {0, 255}}}, false);
  CHECK(sony.key(0x133, true) == press(PadKey::North) && sony.key(0x134, true) == press(PadKey::West));
  CHECK(sony.key(0x138, true) == press(PadKey::LeftTrigger));  // it has no axis for that
  // An older one: the right stick is on Z and RZ.
  PadReader old({{0, {0, 255}}, {2, {0, 255}}, {5, {0, 255}}}, false);
  CHECK(old.axis(2, 0) == Events{(PadMove{PadAxis::RightX, -1.0})} && old.axis(5, 255) == Events{(PadMove{PadAxis::RightY, 1.0})});
  PadReader broken({{0, {5, 5}}}, false);
  CHECK(broken.axis(0, 5).empty());
  // The cross as an axis: straight from one side to the other is two things.
  CHECK(sony.axis(16, -1) == press(PadKey::Left));
  CHECK(sony.axis(16, 1) == (Events{PadPress{PadKey::Left, false}, PadPress{PadKey::Right, true}}));
  CHECK(sony.axis(16, 0) == press(PadKey::Right, false) && sony.axis(17, 1) == press(PadKey::Down));
}

void test_settings() {
  const auto file = std::filesystem::temp_directory_path() / ("pads-" + std::to_string(std::rand()) + ".conf");
  PadSettings s;
  CHECK(!s.load(file) && s.profiles.size() == 2 && s.home);
  s.home = false;
  s.profiles[1].name = "Mine";
  s.profiles[1].actions[PadKey::South] = "run:program a=b";
  s.profiles[1].speed = 150;
  s.pads["aa:bb"] = {"Mine", true};
  CHECK(s.save(file));
  PadSettings again;
  CHECK(again.load(file) && !again.home && again.profiles == s.profiles && again.pads == s.pads);
  CHECK(again.profile_of("aa:bb").name == "Mine" && again.profile_of("other").name == "Standard");
  CHECK(again.free_name("Mine") == "Mine 2" && again.free_name("Mine 2") == "Mine 2");
  again.remove("Standard");
  again.remove("Mine");
  CHECK(again.profiles.size() == 1 && again.profile_of("aa:bb").name == "Mine");
  std::ofstream(file) << "speed=3\nsouth=click\nprofile=A\nspeed=99999\ndead=x\nhome=click\nnorth=x\nprofile=A\nsouth=y\nprofile=\npad=\nuses=A\n";
  CHECK(again.load(file) && again.profiles.size() == 1 && again.profiles[0].speed == 400 && again.profiles[0].dead == 15);
  CHECK(again.profiles[0].action(PadKey::South) == "nothing" && again.profiles[0].action(PadKey::Home) == "nothing" && again.pads.empty());
  std::filesystem::remove(file);
}

struct Desk {
  PadSettings settings;
  std::string log;
  int x = 0, y = 0;
  PadControl control{settings, {.move = [this](int dx, int dy) { x += dx, y += dy; },
                                .button = [this](int button, bool down) { log += (down ? "+" : "-") + std::to_string(button) + " "; },
                                .keys = [this](const std::string &keys, bool down) { log += (down ? "+" : "-") + keys + " "; },
                                .run = [this](const std::string &command) { log += "run:" + command + " "; },
                                .toggle_keyboard = [this] { log += "keyboard "; },
                                .toggle_overlay = [this] { log += "overlay "; },
                                .mouse_changed = [this](const std::string &, bool on) { log += on ? "mouse " : "game "; },
                                .type = [this](PadKey key) { log += "type:" + std::string(name_of(key)) + " "; }}};
  PadControl::Clock::time_point now{};

  void key(PadKey k, bool down, int after = 10) {
    now += milliseconds(after);
    control.hear("a", PadPress{k, down}, now);
  }
  void tap(PadKey k, int after = 10) {
    key(k, true, after);
    key(k, false);
  }
  void wait(int ms) {
    for (const auto end = now + milliseconds(ms); now < end;) {
      now += milliseconds(8);
      if (control.busy()) control.tick(now);
    }
  }
  std::string said() { return std::exchange(log, {}); }
};

void test_home() {
  Desk d;
  d.control.came("a");
  d.tap(PadKey::South);
  CHECK(d.said().empty());  // for the game
  d.tap(PadKey::Home);
  d.tap(PadKey::Home, 600);
  CHECK(d.said().empty());  // too slow for two at once
  d.tap(PadKey::Home, 100);
  CHECK(d.said() == "mouse ");
  d.tap(PadKey::South);
  CHECK(d.said() == "+1 -1 ");
  d.key(PadKey::Home, true);
  d.wait(2400);
  CHECK(d.said().empty());
  d.wait(200);
  CHECK(d.said() == "overlay ");
  d.control.show_overlay(true);
  d.key(PadKey::Home, false);
  CHECK(d.said().empty());  // that was still the same press
  d.tap(PadKey::South);
  d.tap(PadKey::East);
  CHECK(d.said() == "+space -space +Escape -Escape ");
  // The stick is a cross there, once for each time; held, it repeats.
  const auto stick = [&](double to) { d.control.hear("a", PadMove{PadAxis::LeftY, to}, d.now); };
  stick(0.9);
  stick(0.5);
  stick(0);
  CHECK(d.said() == "+Down -Down " && !d.control.busy());
  stick(-1);
  d.wait(700);
  stick(0);
  CHECK(d.said().starts_with("+Up -Up +Up -Up "));
  d.tap(PadKey::Home);
  CHECK(d.said() == "overlay ");
  d.control.show_overlay(false);
  d.settings.home = false;
  d.tap(PadKey::Home);
  d.tap(PadKey::Home);
  CHECK(d.said().empty() && d.control.is_mouse("a"));
}

void test_mouse() {
  Desk d;
  d.settings.pads["a"] = {"Standard", true};
  d.control.came("a");
  CHECK(d.said() == "mouse ");
  const auto stick = [&](PadAxis axis, double to) { d.control.hear("a", PadMove{axis, to}, d.now); };
  stick(PadAxis::LeftX, 0.1);
  CHECK(!d.control.busy());  // none of them rests exactly in the middle
  stick(PadAxis::LeftX, 1);
  d.wait(1000);
  CHECK(d.x > 1000 && d.x < 1200 && d.y == 0);
  d.key(PadKey::LeftTrigger, true);
  const int before = d.x;
  d.wait(1000);
  CHECK(d.x - before > 250 && d.x - before < 400);
  d.key(PadKey::LeftTrigger, false);
  stick(PadAxis::LeftX, 0);
  CHECK(!d.control.busy());
  stick(PadAxis::RightY, -1);
  d.wait(300);
  CHECK(d.said().starts_with("+4 -4 +4 -4 "));
  stick(PadAxis::RightY, 0);
  // Held arrows repeat, as on a keyboard.
  d.key(PadKey::Down, true);
  d.wait(700);
  d.key(PadKey::Down, false);
  const std::string said = d.said();
  CHECK(said.starts_with("+Down -Down +Down ") && said.ends_with("-Down "));
  // What was begun ends, even when the controller goes away.
  d.key(PadKey::South, true);
  d.control.gone("a");
  CHECK(d.said() == "+1 -1 " && !d.control.busy());
}

void test_keyboard() {
  Desk d;
  d.control.came("a");
  d.control.toggle_mouse();
  d.said();
  d.tap(PadKey::North);
  CHECK(d.said() == "keyboard ");
  d.control.show_keyboard(true);
  d.tap(PadKey::Right);
  d.tap(PadKey::South);
  CHECK(d.said() == "type:right type:south ");
  // The stick goes from key to key, and the pointer stays where it is.
  const auto stick = [&](PadAxis axis, double to) { d.control.hear("a", PadMove{axis, to}, d.now); };
  stick(PadAxis::LeftX, 1);
  stick(PadAxis::RightY, 1);
  d.wait(300);
  stick(PadAxis::LeftX, 0);
  stick(PadAxis::RightY, 0);
  CHECK(d.said() == "type:right " && d.x == 0 && d.y == 0 && !d.control.busy());
  d.tap(PadKey::North);
  CHECK(d.said() == "keyboard ");
}

}  // namespace

int main() {
  test_kinds();
  test_reader();
  test_settings();
  test_home();
  test_mouse();
  test_keyboard();
  if (failures) return 1;
  std::puts("good");
}
