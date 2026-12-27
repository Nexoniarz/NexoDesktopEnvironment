// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "store.hpp"
#include "warmth.hpp"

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
  fs::remove_all(dir);
  std::puts(failures ? "unit tests FAILED" : "all unit tests passed");
  return failures ? 1 : 0;
}
