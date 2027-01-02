// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Tests of what the window is made of, without a window: shortcuts, the parts
// of a split tab, and the options.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <string>

#include "actions.hpp"
#include "options.hpp"
#include "splits.hpp"

using namespace nexo;

namespace {

int failures = 0;

void check(bool good, const char *what, int line) {
  if (good) return;
  std::fprintf(stderr, "line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(what) check((what), #what, __LINE__)

void test_shortcuts() {
  const auto key = nde::parse_shortcut("Ctrl+Shift+T");
  CHECK(key && key->key == 't' && key->control && key->shift && !key->alt);
  CHECK(text_of(*key) == "Ctrl+Shift+T");
  CHECK(nde::parse_shortcut("ctrl+plus") == (Shortcut{.key = '+', .control = true}));
  CHECK(nde::parse_shortcut("Ctrl++") == (Shortcut{.key = '+', .control = true}));
  CHECK(nde::parse_shortcut("F11") == (Shortcut{.key = 0xffc8}));
  for (const char *wrong : {"", "Ctrl+", "Ctrl", "Super+T", "F0", "F25", "F1x", "Ctrl+Nothing", "Ctrl+\xc4\x85"})
    CHECK(!nde::parse_shortcut(wrong));

  std::set<Action> seen;
  std::set<std::string> names, keys;
  for (const ActionInfo &info : actions()) {
    CHECK(seen.insert(info.action).second && names.insert(info.name).second);
    const std::vector<Shortcut> parsed = nde::parse_shortcuts(info.keys);
    CHECK(text_of(parsed) == info.keys);  // so nothing in the table is misspelt
    for (const Shortcut &one : parsed) CHECK(nde::fits(one) && keys.insert(nde::text_of(one)).second);
  }
  CHECK(seen.size() == kActions);

  Shortcuts all = first_shortcuts();
  CHECK(action_for(all, {.key = 'T', .control = true, .shift = true}) == Action::NewTab);
  CHECK(!action_for(all, {.key = 't', .control = true}));
  give(all, Action::Reset, {*key});
  CHECK(action_for(all, *key) == Action::Reset && all[static_cast<std::size_t>(Action::NewTab)].empty());
  CHECK(!nde::fits({.key = 'a'}) && !nde::fits({.key = 'a', .shift = true}) && !nde::fits({.key = 0xffe3, .control = true}));
  CHECK(!nde::fits({.key = 0xff0d}) && nde::fits({.key = 0xffbe}) && nde::fits({.key = 0xff63, .shift = true}));
}

// The parts and the borders fill the area, each place once.
bool fills(const Splits &splits, Area all) {
  std::vector<int> times(static_cast<std::size_t>(all.w * all.h));
  const auto count = [&](Area a) {
    for (int y = a.y; y < a.y + a.h; ++y)
      for (int x = a.x; x < a.x + a.w; ++x) {
        if (x < all.x || y < all.y || x >= all.x + all.w || y >= all.y + all.h) return false;
        ++times[static_cast<std::size_t>((y - all.y) * all.w + x - all.x)];
      }
    return true;
  };
  for (const Splits::Part &part : splits.parts(all)) if (!count(part.area)) return false;
  for (const Splits::Border &border : splits.borders(all)) if (!count(border.area)) return false;
  for (const int n : times) if (n != 1) return false;
  return true;
}

void test_splits() {
  constexpr Area kAll{10, 20, 405, 305};
  Splits splits(1);
  splits.split(1, 2, false);  // 1 | 2
  splits.split(2, 3, true);   // 2 over 3
  const auto parts = splits.parts(kAll);
  CHECK(parts.size() == 3 && parts[0].terminal == 1 && parts[0].area == (Area{10, 20, 200, 305}));
  CHECK(parts[1].area == (Area{215, 20, 200, 150}) && parts[2].area == (Area{215, 175, 200, 150}));
  CHECK(fills(splits, kAll));
  CHECK(splits.neighbour(1, Way::Right, kAll) == 2 && splits.neighbour(3, Way::Up, kAll) == 2);
  CHECK(splits.neighbour(3, Way::Left, kAll) == 1 && splits.neighbour(1, Way::Left, kAll) == -1);
  splits.drag(0, 110, kAll);
  CHECK(splits.parts(kAll)[0].area.w == 100);
  splits.drag(0, -500, kAll);
  CHECK(splits.parts(kAll)[0].area.w == 40);  // never gone
  splits.grow(3, Way::Right, 60, kAll);
  CHECK(splits.parts(kAll)[0].area.w == 100);
  splits.grow(3, Way::Up, 50, kAll);
  CHECK(splits.parts(kAll)[2].area.h == 200);
  splits.remove(1);
  CHECK(splits.parts(kAll).size() == 2 && splits.parts(kAll)[0].area.w == 405);
  splits.remove(2);
  splits.remove(3);  // the last one stays
  CHECK(splits.parts(kAll).size() == 1 && splits.parts(kAll)[0].area == kAll);

  std::mt19937 random(7);
  const auto up_to = [&random](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
  Splits any(0);
  std::set<int> there{0};
  for (int i = 1; i < 2000; ++i) {
    const int at = *std::next(there.begin(), up_to(static_cast<int>(there.size())));
    const Area all{up_to(9), up_to(9), 1 + up_to(120), 1 + up_to(120)};
    if (up_to(2) && there.size() < 12) {
      any.split(at, i, up_to(2) != 0);
      there.insert(i);
    } else if (there.size() > 1) {
      any.remove(at);
      there.erase(at);
    }
    const auto borders = any.borders(kAll);
    if (!borders.empty()) any.drag(static_cast<std::size_t>(up_to(static_cast<int>(borders.size()))), up_to(400), kAll);
    any.grow(at, static_cast<Way>(up_to(4)), up_to(99), kAll);
    CHECK(any.parts(all).size() == there.size() && borders.size() + 1 == there.size());
    CHECK(fills(any, kAll) || there.size() > 4);  // many need more room than there is
  }
}

void test_options() {
  const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("nexo-options-" + std::to_string(std::random_device{}()));
  std::filesystem::create_directories(folder / "nexo");
  setenv("XDG_CONFIG_HOME", folder.c_str(), 1);
  const auto file = folder / "nexo" / "terminal.conf";
  const auto text = [&file] {
    std::ostringstream out;
    out << std::ifstream(file).rdbuf();
    return out.str();
  };
  Options options;
  CHECK(options.save());
  const std::string first = text();
  CHECK(first.find("key.") == std::string::npos);  // only what the user changed
  options.title = "one = two";
  options.title_from = TitleFrom::OwnFirst;
  options.cursor = vt::CursorForm::Bar;
  options.palette[15] = 0x123456;
  options.selection = 0x00abcd;
  options.habits.word_ends = U" \t\\s\u2502,";
  options.habits.ambiguous_wide = true;
  options.backspace = EraseKey::ControlH;
  options.shortcuts[static_cast<std::size_t>(Action::Copy)].clear();
  give(options.shortcuts, Action::Reset, {{.key = 0xffbe, .control = true}});
  CHECK(options.save());
  Options read;
  read.load();
  CHECK(read.title == options.title && read.title_from == options.title_from && read.cursor == options.cursor);
  CHECK(read.palette == options.palette && read.selection == options.selection && !read.cursor_text);
  CHECK(read.habits.word_ends == options.habits.word_ends && read.habits.ambiguous_wide);
  CHECK(read.backspace == EraseKey::ControlH && read.shortcuts == options.shortcuts);
  const std::string second = text();
  CHECK(read.save() && text() == second);

  std::ofstream(file) << "font-size = 999\nopacity=-4\ncursor = round\nbold = maybe\nhistory = 12x\n"
                         "text-colour = #12\nfont =\nkey.copy = Ctrl+F1 nonsense\nkey.none = F1\nword-ends = \\\n\xff\xfe = 3\n=\n";
  Options wrong;
  wrong.load();
  CHECK(wrong.font_size == Options::kLargest && wrong.opacity == Options::kLeastOpacity && wrong.bold);
  CHECK(wrong.cursor == vt::CursorForm::Block && wrong.history == Options().history && wrong.text == Options().text);
  CHECK(wrong.font == "monospace" && text_of(wrong.shortcuts[static_cast<std::size_t>(Action::Copy)]) == "Ctrl+F1");
  std::filesystem::remove_all(folder);
}

}  // namespace

int main() {
  test_shortcuts();
  test_splits();
  test_options();
  if (failures == 0) std::puts("all tests of the parts passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
