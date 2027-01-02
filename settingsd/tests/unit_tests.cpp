// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "borrowed.hpp"
#include "edifier.hpp"
#include "store.hpp"
#include "warmth.hpp"
#include "xsettings.hpp"
#include "resources.hpp"

using namespace nde;
namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

std::string read(const fs::path &file) {
  std::ifstream in(file);
  return {std::istreambuf_iterator<char>(in), {}};
}

void test_headphones() {
  using namespace std::string_view_literals;
  using namespace std::string_literals;
  constexpr std::string_view kSixty = "\xBB\xEC\xD0\0\1\x99\x11"sv;  // what a WH950NB says
  static_assert(edifier_battery(kSixty) == 60);
  CHECK(edifier_battery("\xBB\xEC\xC6\0\1\0\x6E"s + std::string(kSixty)) == 60);  // after something else
  CHECK(!edifier_battery(kSixty.substr(0, 6)) && !edifier_battery(""sv));
  CHECK(!edifier_battery("\xBB\xEC\xD0\0\1\x99\x12"sv));     // a wrong sum
  CHECK(!edifier_battery("\xBB\xEC\xD0\0\1\0\x78"sv));       // 165 %
  CHECK(!edifier_battery("\xBB\xEC\xD0\xFF\xFF\x99\x11"sv));  // more than there is
}

void test_accents() {
  Store store(fs::path{});
  CHECK(store.set("Accent", std::string("#12ab00")) != Store::Result::Wrong);
  CHECK(store.text("Accent") == "#12ab00");
  CHECK(store.set("Accent", std::string("#12AB00")) == Store::Result::Wrong && store.set("Accent", std::string("pink")) == Store::Result::Wrong);
  CHECK(store.set("Theme", std::string("#12ab00")) == Store::Result::Wrong);
  CHECK(store.set("StyleCorners", std::string("soft")) != Store::Result::Wrong && store.set("StyleCorners", std::string("odd")) == Store::Result::Wrong);
}

void test_ini() {
  const std::string text = "; mine\n[A]\nx = 1\ny=2\n\n[B][C]\nx=3";
  CHECK(ini_value(text, "A", "x") == "1" && ini_value(text, "B][C", "x") == "3");
  CHECK(!ini_value(text, "A", "z") && !ini_value(text, "B", "x") && !ini_value("", "A", "x"));
  CHECK(with_ini_value(text, "A", "x", "9") == "; mine\n[A]\nx=9\ny=2\n\n[B][C]\nx=3");
  CHECK(with_ini_value(text, "A", "z", "9") == "; mine\n[A]\nx = 1\ny=2\nz=9\n\n[B][C]\nx=3");
  CHECK(with_ini_value(text, "B][C", "z", "9") == text + "\nz=9\n");
  CHECK(with_ini_value(text, "D", "z", "9") == text + "\n\n[D]\nz=9\n");
  CHECK(with_ini_value(text, "A", "y", std::nullopt) == "; mine\n[A]\nx = 1\n\n[B][C]\nx=3");
  const std::string lines = "[A]\nx=1\n";
  CHECK(with_ini_value(with_ini_value(lines, "D", "z", "9"), "D", "z", std::nullopt) == lines);
  CHECK(with_ini_value(with_ini_value("", "D", "z", "9"), "D", "z", std::nullopt).empty());
  for (const std::string own : {"", "a {}", "a {}\n", "\n\n"}) {
    const std::string with = nde::with_own_part(own, "b {}");
    CHECK(with.starts_with(own) && with != own && with.find("b {}") != std::string::npos);
    CHECK(nde::with_own_part(with, "") == own);
    CHECK(nde::with_own_part(with, "c {}") == nde::with_own_part(own, "c {}"));
    CHECK(nde::with_own_part(with + "theirs", "") == own + "theirs");
    CHECK(nde::with_own_part(with.substr(0, with.size() - 5), "") == with.substr(0, with.size() - 5));  // not ours to guess
  }
}

void test_borrowed(const fs::path &folder) {
  const std::string mine = "[General]\nColorScheme=Mine\nfont=A\tB\n\n[Other]\nx=1\n";
  std::ofstream(folder / "kdeglobals") << mine;
  fs::permissions(folder / "kdeglobals", fs::perms::owner_read | fs::perms::owner_write);
  const fs::path journal = folder / "nexo" / "journal";
  Borrowed borrowed(folder, journal);
  const auto line = [](const char *key, const char *value) { return Borrowed::Line{"kdeglobals", "General", key, value}; };
  const Borrowed::Line made{"qt5ct/qt5ct.conf", "Appearance", "custom_palette", "true"};
  CHECK(borrowed.hold({line("ColorScheme", "NDE"), line("font", "C"), {"kdeglobals", "Icons", "Theme", "T"}, made}));
  CHECK(read(folder / "kdeglobals") == "[General]\nColorScheme=NDE\nfont=C\n\n[Other]\nx=1\n\n[Icons]\nTheme=T\n");
  CHECK(read(folder / made.file) == "[Appearance]\ncustom_palette=true\n");
  CHECK((fs::status(folder / "kdeglobals").permissions() & fs::perms::others_read) == fs::perms::none);
  // Another program that does it again, as after a crash, and with less.
  Borrowed next(folder, journal);
  CHECK(next.hold({line("ColorScheme", "NDE-2"), line("font", "C")}));
  CHECK(read(folder / "kdeglobals") == "[General]\nColorScheme=NDE-2\nfont=C\n\n[Other]\nx=1\n");
  CHECK(!fs::exists(folder / made.file));
  CHECK(next.give_back() && read(folder / "kdeglobals") == mine && !fs::exists(journal));
  // What the user has changed meanwhile stays.
  CHECK(next.hold({line("ColorScheme", "NDE"), line("font", "C")}));
  std::ofstream(folder / "kdeglobals") << "[General]\nColorScheme=New\nfont=C\n";
  CHECK(next.give_back() && read(folder / "kdeglobals") == "[General]\nColorScheme=New\nfont=A\tB\n");
  // Links aren't ours, and a journal can't lead elsewhere.
  fs::create_symlink(folder / "kdeglobals", folder / "link");
  const std::vector<Borrowed::Line> through_link{{"link", "General", "ColorScheme", "NDE"}};
  CHECK(next.hold(through_link) && fs::is_symlink(folder / "link"));
  CHECK(read(folder / "kdeglobals").find("New") != std::string::npos);
  std::ofstream(journal) << "../kdeglobals\tGeneral\tfont\tA\t-\t\nnonsense\n";
  CHECK(next.give_back() && !fs::exists(journal));
}

void test_xsettings() {
  const std::string text = xsettings_text({{"Net/ThemeName", "abc"}}, 7);
  constexpr std::size_t kHeader = 12, kName = 4 + 16, kSerial = 4, kValue = 4 + 4;  // with their fillers
  CHECK(text.size() == kHeader + kName + kSerial + kValue);
  CHECK(text.substr(kHeader + 4, 13) == "Net/ThemeName" && text.substr(text.size() - 4) == std::string("abc\0", 4));
  const std::string number = xsettings_text({{"Gtk/X", -2}}, 7);
  constexpr std::size_t kShortName = 4 + 8;
  CHECK(number.size() == kHeader + kShortName + kSerial + 4 && number[kHeader] == 0);
}

void test_resources() {
  const std::string text = "Xcursor.themes:\tno\nXcursor.theme:   A b\nXft.dpi:\t96";
  CHECK(resource(text, "Xcursor.theme") == "A b" && !resource(text, "Xcursor") && resource(text, "Xft.dpi") == "96");
  CHECK(resource("a:", "a") == "" && !resource("", "a") && !resource("a", "a"));
  CHECK(with_resource(text, "Xcursor.theme", std::nullopt) == "Xcursor.themes:\tno\nXft.dpi:\t96");
  CHECK(with_resource(text, "Xft.dpi", "120") == "Xcursor.themes:\tno\nXcursor.theme:   A b\nXft.dpi:\t120\n");
  CHECK(with_resource("", "a", "b") == "a:\tb\n" && with_resource("a:\tb", "a", std::nullopt).empty());
}

void test_store(const fs::path &file) {
  using Result = Store::Result;
  Store store(file);
  store.load();
  CHECK(!store.on("NightLight") && store.number("NightLightTemperature") == 4000);
  CHECK(store.set("NightLight", true) == Result::Changed);
  CHECK(store.set("NightLight", true) == Result::Same);
  CHECK(store.set("NightLight", 1U) == Result::Wrong);
  CHECK(store.set("None", true) == Result::Unknown);
  CHECK(store.set("NightLightTemperature", 1999U) == Result::Wrong);
  CHECK(store.set("NightLightTemperature", 6501U) == Result::Wrong);
  CHECK(store.set("NightLightTemperature", 2000U) == Result::Changed);
  const auto picture = [&](const std::string &path) { return store.set("Wallpaper", path); };
  CHECK(picture("/a/żółw 🐢.png") == Result::Changed);
  CHECK(picture("relative.png") == Result::Wrong && picture("/a\nnight-light=yes") == Result::Wrong);
  CHECK(picture("/\xff") == Result::Wrong && picture("/\xc5") == Result::Wrong);
  CHECK(picture("/\xc0\xaf") == Result::Wrong && picture("/\xed\xa0\x80") == Result::Wrong);
  CHECK(picture("/" + std::string(4096, 'x')) == Result::Wrong);
  CHECK(store.set("WallpaperFit", std::string("fit")) == Result::Changed);
  CHECK(store.set("WallpaperFit", std::string("none")) == Result::Wrong);
  CHECK(store.set("WallpaperFit", true) == Result::Wrong);
  {
    Store again(file);
    again.load();
    CHECK(std::get<std::string>(again.find("Wallpaper")->value) == "/a/żółw 🐢.png");
    CHECK(std::get<std::string>(again.find("WallpaperFit")->value) == "fit");
  }
  Store again(file);
  again.load();
  CHECK(again.on("NightLight") && !again.on("DoNotDisturb"));
  CHECK(again.number("NightLightTemperature") == 2000);
  CHECK(!again.on("NightLightTemperature") && again.number("NightLight") == 0);

  std::ofstream(file) << "night-light=maybe\nnight-light-temperature=99999999999\n"
                         "do-not-disturb=yes\nother=1\n";
  Store odd(file);
  odd.load();
  CHECK(!odd.on("NightLight") && odd.on("DoNotDisturb"));
  CHECK(odd.number("NightLightTemperature") == 4000);
  std::ofstream(file) << "night-light-temperature=3000K\n";
  Store text(file);
  text.load();
  CHECK(text.number("NightLightTemperature") == 4000);
  Store nowhere("/proc/none/settings.conf");
  CHECK(nowhere.set("NightLight", true) == Result::NotSaved && nowhere.on("NightLight"));
}

void test_warmth() {
  const Warmth day = warmth(6500), evening = warmth(4000), candle = warmth(1000);
  CHECK(day.red == 1 && day.green == 1 && day.blue == 1);
  CHECK(evening.red == 1 && evening.green > 0.75 && evening.green < 0.85);
  CHECK(evening.blue > 0.6 && evening.blue < 0.7);
  CHECK(candle.blue == 0 && candle.green > 0 && warmth(0).green == 0);
  CHECK(straight_ramp(0).empty() && straight_ramp(1).size() == 1);
  const auto ramp = straight_ramp(256);
  CHECK(ramp.front() == 0 && ramp.back() == 65535 && ramp[1] == 257);
  CHECK(close_to(ramp, scaled(ramp, 0.999)) && !close_to(ramp, scaled(ramp, 0.9)));
  CHECK(!close_to(ramp, {}));
  CHECK(scaled(ramp, 1) == ramp && scaled(ramp, 0.5).back() == 32768 && scaled(ramp, 9) == ramp);
}

}  // namespace

int main() {
  std::string name = (fs::temp_directory_path() / "nde-test-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  const fs::path dir = name;
  test_store(dir / "nexo/settings.conf");
  test_warmth();
  test_ini();
  test_headphones();
  test_accents();
  fs::create_directories(dir / "borrowed");
  test_borrowed(dir / "borrowed");
  test_xsettings();
  test_resources();
  fs::remove_all(dir);
  std::puts(failures ? "unit tests FAILED" : "all unit tests passed");
  return failures ? 1 : 0;
}
