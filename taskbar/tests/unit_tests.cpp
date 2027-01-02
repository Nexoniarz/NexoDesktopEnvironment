// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <unistd.h>

#include <cerrno>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "apps.hpp"
#include "launch.hpp"
#include "place.hpp"
#include "bookmarks.hpp"
#include "settings.hpp"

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

using Words = std::vector<std::string>;

Words command(std::string_view exec) {
  App app;
  app.name = "My App";
  app.icon = "pic";
  return split_command(exec, app, "/x/a.desktop");
}

void test_command() {
  CHECK(command("kate -b %U") == Words({"kate", "-b"}));
  CHECK(command("  a   b\t") == Words({"a", "b"}));
  CHECK(command(R"("/opt/my app/run" "a \"b\" \$c" "")") ==
        Words({"/opt/my app/run", "a \"b\" $c", ""}));
  CHECK(command("a %i %c %k 100%% --file=%f") ==
        Words({"a", "--icon", "pic", "My App", "/x/a.desktop", "100%", "--file="}));
  CHECK(command("flatpak run x @@u %U @@") == Words({"flatpak", "run", "x", "@@u", "@@"}));
  CHECK(command("a; rm -rf $HOME") == Words({"a;", "rm", "-rf", "$HOME"}));  // never a shell
  CHECK(command("a \"b").empty());
  CHECK(command("a %") == Words({"a", "%"}));
  CHECK(command("a \"b\\").empty());
  CHECK(command("").empty());
}

void test_parse() {
  const AppContext pl{"pl_PL.UTF-8", {"NDE"}, {"/bin"}};
  const std::string head = "[Desktop Entry]\nType=Application\nName=Files\nExec=f %U\n";
  auto app = parse_app(head + "Name[pl]=Pliki\nName[de]=Dateien\n[Desktop Action x]\nName=No\n",
                       "f.desktop", "", pl);
  CHECK(app && app->name == "Pliki" && app->listed && app->command == Words({"f"}));
  app = parse_app(head + "Actions=new;bad;gone;\n[Desktop Action new]\nName=New\nName[pl]=Nowe\n"
                         "Exec=f --new %U\n[Desktop Action bad]\nName=Bad\n", "f.desktop", "", pl);
  CHECK(app && app->actions.size() == 1 && app->actions[0].name == "Nowe" &&
        app->actions[0].command == Words({"f", "--new"}));
  app = parse_app(head + "Name[pl]=Pliki\nName[pl_PL]=Pliki PL\r\n", "f.desktop", "", pl);
  CHECK(app && app->name == "Pliki PL");
  CHECK(!parse_app(head + "OnlyShowIn=XFCE;\n", "f.desktop", "", pl)->listed);
  CHECK(parse_app(head + "OnlyShowIn=XFCE;NDE;\n", "f.desktop", "", pl)->listed);
  CHECK(!parse_app(head + "NotShowIn=NDE\n", "f.desktop", "", pl)->listed);
  CHECK(!parse_app(head + "NoDisplay=true\n", "f.desktop", "", pl)->listed);
  CHECK(!parse_app(head + "TryExec=/no/such\n", "f.desktop", "", pl)->listed);
  CHECK(!parse_app("[Desktop Entry]\nType=Link\nName=a\nExec=a\n", "f.desktop", "", pl));
  CHECK(!parse_app("[Desktop Entry]\nType=Application\nName=a\n", "f.desktop", "", pl));
  CHECK(!parse_app("", "f.desktop", "", pl));
  CHECK(!parse_app("[\n=\n[]\nx", "f.desktop", "", pl));
}

void write(const fs::path &file, const std::string &text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file) << text;
}

void test_apps(const fs::path &dir) {
  const auto entry = [](const std::string &rest) {
    return "[Desktop Entry]\nType=Application\n" + rest;
  };
  write(dir / "a/applications/gone.desktop", "[Desktop Entry]\nHidden=true\n");
  write(dir / "a/applications/kde/kate.desktop", entry("Name=Mine\nExec=kate\n"));
  write(dir / "b/applications/gone.desktop", entry("Name=Gone\nExec=gone\n"));
  write(dir / "b/applications/kde-kate.desktop", entry("Name=Theirs\nExec=kate\n"));
  write(dir / "b/applications/org.example.Chat.desktop", entry("Name=Chat\nExec=flatpak run c\n"));
  write(dir / "b/applications/game.desktop", entry("Name=Game\nExec=steam steam://rungameid/1\nIcon=steam_icon_1\n"));
  write(dir / "b/applications/game-link.desktop", entry("Name=Game\nExec=/s/steamapps/common/Game/bin/link %U\n"));
  write(dir / "b/applications/game-tool.desktop", entry("Name=Tool\nExec=/s/steamapps/common/Game/tool.sh %U\n"));
  write(dir / "b/applications/web.desktop", entry("Name=Web\nExec=/x/browse\nStartupWMClass=Bz\n"));
  Apps apps;
  apps.load({dir / "a", dir / "missing", dir / "b"}, {"C", {"NDE"}, {}});
  CHECK(!apps.get("gone.desktop"));
  CHECK(apps.get("kde-kate.desktop") && apps.get("kde-kate.desktop")->name == "Mine");
  const auto who = [&](const Words &names) {
    const App *app = apps.of_window(names);
    return app ? app->name : "";
  };
  CHECK(who({"BZ"}) == "Web");
  CHECK(who({"browse"}) == "Web");
  CHECK(who({"", "chat"}) == "Chat");
  CHECK(who({"org.example.chat"}) == "Chat");
  CHECK(who({".kate-wrapped"}) == "Mine");
  CHECK(who({"flatpak"}).empty());
  CHECK(who({"unknown", ""}).empty());

  write(dir / "config/mimeapps.list",
        "[Default Applications]\ninode/directory=missing.desktop;web.desktop;\n");
  setenv("XDG_CONFIG_HOME", (dir / "config").c_str(), 1);
  CHECK(apps.get("game-link.desktop")->icon == "steam_icon_1" && apps.get("game-tool.desktop")->icon == "steam_icon_1");
  CHECK(apps.get("web.desktop")->icon.empty());
  const std::vector<fs::path> folders{dir / "a", dir / "missing", dir / "b"};
  const AppContext context{"C", {"NDE"}, {}};
  CHECK(!apps.load(folders, context) && apps.get("web.desktop"));  // the same as before
  write(dir / "b/applications/sub/late.desktop", entry("Name=Late\nExec=/x/late\n"));
  CHECK(apps.load(folders, context) && apps.get("sub-late.desktop"));
  fs::remove(dir / "b/applications/sub/late.desktop");
  CHECK(apps.load(folders, context) && !apps.get("sub-late.desktop"));
  CHECK(default_app("inode/directory", apps) == "web.desktop");
}

void test_settings(const fs::path &dir) {
  const fs::path file = dir / "new/nexo/taskbar.conf";
  TaskbarSettings bar(file);
  CHECK(!bar.load());
  bar.pinned = {"a.desktop", "b.desktop"};
  bar.toggle("a.desktop");
  bar.toggle("c.desktop");
  bar.toggle("d.desktop");
  bar.move("d.desktop", 0);
  bar.move("b.desktop", 99);
  bar.move("unknown", 0);
  CHECK(bar.save());
  TaskbarSettings again(file);
  CHECK(again.load());
  CHECK(again.pinned == Words({"d.desktop", "c.desktop", "b.desktop"}));
  write(file, "pinned=x\npinned=x\njunk\npinned=\n");
  CHECK(again.load() && again.pinned == Words({"x"}));
  CHECK(!TaskbarSettings("/proc/none/taskbar.conf").save());

  const fs::path tiles = dir / "new/nexo/start.conf";
  write(tiles, "tile=a.desktop wide\ntile=b.desktop\ntile=a.desktop small\ntile=c.desktop odd\n");
  StartSettings start(tiles);
  CHECK(start.load() && start.tiles.size() == 3);
  CHECK(start.tiles[0] == (Tile{"a.desktop", TileSize::Wide}));
  CHECK(!start.find("missing.desktop") && !start.tiles[1].hue);
  start.find("b.desktop")->size = TileSize::Large;
  start.find("b.desktop")->hue = Hue::Rose;
  start.find("a.desktop")->hue = Hue::Plain;  // plain on purpose
  start.pattern = Pattern::Rings;
  start.background = Hue::Green;
  start.toggle("c.desktop");
  CHECK(start.save());
  StartSettings start_again(tiles);
  CHECK(start_again.load() && start_again.tiles == start.tiles && start.tiles.size() == 2);
  CHECK(start_again.pattern == Pattern::Rings && start_again.background == Hue::Green);
  StartSettings desk(tiles);  // from before there was a tile for the desktop
  CHECK(desk.load() && desk.offer_desktop() && !desk.offer_desktop());
  CHECK(desk.tiles.size() == 3 && desk.tiles[0] == (Tile{StartSettings::kDesktop, TileSize::Wide}));
  desk.toggle(StartSettings::kDesktop);
  CHECK(desk.save() && desk.load() && !desk.offer_desktop() && desk.tiles.size() == 2);  // removed for good
  desk.toggle("c.desktop");
  const auto order = [&desk] {
    std::string ids;
    for (const Tile &tile : desk.tiles) ids += tile.id[0];
    return ids;
  };
  const std::string first = desk.tiles[0].id, second = desk.tiles[1].id, last = desk.tiles[2].id, before = order();
  desk.move(first, last);
  CHECK(order() == before.substr(1) + before[0]);
  desk.move(first, second);
  CHECK(order() == before);
  desk.move(first, "");
  CHECK(order() == before.substr(1) + before[0]);
  desk.move("missing.desktop", first);
  desk.move(first, "missing.desktop");
  CHECK(desk.tiles.size() == 3 && desk.tiles[2].id == first);
  write(tiles, "pattern=none such\nbackground=\ntile=my app.desktop red small\ntile=\n");
  StartSettings odd(tiles);
  CHECK(odd.load() && odd.pattern == Pattern::Ribbons && odd.background == Hue::Violet);
  CHECK(odd.tiles.size() == 1);
  CHECK(odd.tiles[0] == (Tile{"my app.desktop", TileSize::Small, Hue::Red}));
}

void test_groups(const fs::path &dir) {
  const fs::path file = dir / "groups/start.conf";
  write(file, "tile=a.desktop\ngroup=Gry\ntile=b.desktop\ntile=c.desktop\ngroup=empty\n");
  StartSettings start(file);
  CHECK(start.load() && start.groups == std::vector<std::string>({"", "Gry"}));
  CHECK(start.tiles[0].group == 0 && start.tiles[2].group == 1);
  start.move("a.desktop", "b.desktop");  // alone in its group, which goes
  start.tidy();
  CHECK(start.groups == std::vector<std::string>({"Gry"}) && start.tiles.size() == 3);
  start.put_into("b.desktop", 1);
  start.groups[1] = "Praca";
  CHECK(start.tiles[2].id == "b.desktop" && start.tiles[2].group == 1);
  start.put_into("c.desktop", 9);  // there is no such one
  start.put_into("none", 1);
  CHECK(start.save());
  StartSettings again(file);
  CHECK(again.load() && again.groups == start.groups && again.tiles == start.tiles);
  const std::vector<Place> places = place_tiles(start.tiles, 8);
  CHECK(places[0].column < kGroupColumns && places[2].column == kGroupColumns && places[2].row == 0);
  again.toggle("b.desktop");
  CHECK(again.groups.size() == 1);
  for (const char *id : {"a.desktop", "c.desktop"}) again.toggle(id);
  CHECK(again.tiles.empty() && again.groups.size() == 1);
}

void test_bookmarks(const fs::path &dir) {
  CHECK(bookmark_address(" nexo.org ") == "https://nexo.org");
  CHECK(bookmark_address("localhost:631/a") == "https://localhost:631/a");
  CHECK(bookmark_address("mailto:a@b.c") == "mailto:a@b.c" && bookmark_address("smb://nas/x") == "smb://nas/x");
  for (const char *bad : {"", "  ", "a b", "x\"; rm", "$(x)", "-o:x", "http:", "a\nb"}) CHECK(bookmark_address(bad).empty());
  CHECK(bookmark_entry("a\nExec=x", "file:///a%20b").find("\nExec=xdg-open \"file:///a%%20b\"\n") != std::string::npos);
  CHECK(bookmark_entry("a\nExec=x", "file:///a").find("\nExec=x\n") == std::string::npos);
  const fs::path folder = dir / "bookmarks";
  const auto one = add_bookmark(folder, "One", "https://a"), two = add_bookmark(folder, "Two", "https://b");
  CHECK(one && two && *one != *two && is_bookmark(*one) && fs::exists(folder / *two));
  remove_bookmark(folder, *one);
  CHECK(!fs::exists(folder / *one) && fs::exists(folder / *two));
  write(dir / "program.desktop", "x");
  remove_bookmark(dir, "program.desktop");
  CHECK(fs::exists(dir / "program.desktop") && !is_bookmark("nexo-bookmark-/../x.desktop"));
  CHECK(!add_bookmark("/proc/none", "a", "https://a"));
}

void test_colours() {
  const auto hue = [](std::vector<unsigned char> pixel, int count = 100) {
    std::vector<unsigned char> pixels(200 * pixel.size(), 255);  // white
    for (std::size_t i = 0; i < static_cast<std::size_t>(count) * pixel.size(); ++i)
      pixels[i] = pixel[i % pixel.size()];
    return main_hue(pixels, pixel.size());
  };
  for (const HueInfo &h : kHues)  // each is nearest to itself
    CHECK(hue({static_cast<unsigned char>(h.rgb >> 16), static_cast<unsigned char>(h.rgb >> 8),
               static_cast<unsigned char>(h.rgb)}) == h.hue);
  CHECK(hue({255, 0, 0}) == Hue::Red && hue({255, 0, 20}) == Hue::Red);
  CHECK(hue({0, 200, 220}) == Hue::Blue && hue({120, 200, 40}) == Hue::Green);
  CHECK(hue({80, 82, 85}) == Hue::Plain);
  CHECK(hue({0, 0, 255, 10}) == Hue::Plain);     // hardly to be seen
  CHECK(hue({0, 0, 255, 255}, 2) == Hue::Plain);  // a speck
  CHECK(main_hue({}, 3) == Hue::Plain && main_hue({}, 0) == Hue::Plain);
  for (const char *name : {"", "a", "ą", "xterm.desktop"}) CHECK(hue_for_name(name) != Hue::Plain);
  CHECK(hue_for_name("a") == hue_for_name("a"));
}

void test_places() {
  std::vector<Tile> tiles;
  const TileSize sizes[] = {TileSize::Small, TileSize::Medium, TileSize::Wide, TileSize::Large};
  for (int i = 0; i < 60; ++i) tiles.push_back({std::to_string(i), sizes[i * 7 % 4]});
  for (const int rows : {-1, 0, 4, 5, 7, 12}) {
    const std::vector<Place> places = place_tiles(tiles, rows);
    CHECK(places.size() == tiles.size());
    for (std::size_t i = 0; i < places.size(); ++i) {
      const Place &a = places[i];
      CHECK(a.row >= 0 && a.row + a.height <= std::max(rows, 4));
      CHECK(a.column / kGroupColumns == (a.column + a.width - 1) / kGroupColumns);
      for (std::size_t j = 0; j < i; ++j) {
        const Place &b = places[j];
        CHECK(a.column >= b.column + b.width || b.column >= a.column + a.width ||
              a.row >= b.row + b.height || b.row >= a.row + a.height);
      }
    }
  }
  CHECK(place_tiles({}, 4).empty());
  // Small ones by four, whatever stands between them in their order.
  const std::vector<Tile> mixed{{"a", TileSize::Small}, {"b", TileSize::Small}, {"c", TileSize::Medium}, {"d", TileSize::Small},
                                {"e", TileSize::Small}, {"f", TileSize::Medium}, {"g", TileSize::Small}, {"h", TileSize::Small}};
  const std::vector<Place> places = place_tiles(mixed, 8);
  const auto at = [&](std::size_t i, int column, int row) { return places[i].column == column && places[i].row == row; };
  CHECK(at(0, 0, 0) && at(1, 1, 0) && at(3, 0, 1) && at(4, 1, 1));
  CHECK(at(2, 2, 0) && at(5, 0, 2) && at(6, 2, 2) && at(7, 3, 2));
}

void test_bar_places() {
  const Rect screen{100, 50, 1000, 600};  // one of several
  for (const Side side : {Side::Bottom, Side::Top, Side::Left, Side::Right})
    for (const bool small : {false, true})
      for (const bool floating : {false, true}) {
        BarPlace p{.edge = side, .small = small, .floating = floating};
        const Rect whole = p.whole(screen), rest = p.rest(screen, screen);
        CHECK(!whole.overlaps(rest));
        CHECK(whole.w * whole.h + rest.w * rest.h == screen.w * screen.h);
        Rect last = p.rect(screen);
        for (p.out = 0; p.out <= p.hidden(); ++p.out) {  // it slides without leaving the screen
          const Rect r = p.rect(screen);
          CHECK(r.x >= screen.x && r.y >= screen.y && r.x + r.w <= screen.x + screen.w &&
                r.y + r.h <= screen.y + screen.h);
          CHECK(p.shift() <= 0);
          last = r;
        }
        CHECK((p.vertical() ? last.w : last.h) == BarPlace::kStrip);
        CHECK((p.vertical() ? last.h == screen.h : last.w == screen.w));  // found in the corners too
        // What opens beside it covers neither the bar nor anything outside of the screen.
        for (const int at : {100, 600, 1080}) {
          const Rect part{at, 70, 40, 40}, beside = p.beside(part, 300, 200, screen, screen);
          CHECK(!beside.overlaps(whole) && beside.overlaps(rest));
          CHECK(beside.x >= screen.x && beside.x + beside.w <= screen.x + screen.w &&
                beside.y >= screen.y && beside.y + beside.h <= screen.y + screen.h);
        }
      }
  CHECK(side_by_name("left") == Side::Left && side_by_name("x") == Side::Bottom);
  CHECK(hiding_by_name("smart") == Hiding::Smart && hiding_by_name("") == Hiding::Off);
}

void test_launch(const fs::path &dir) {
  CHECK(launch({"/no/such/program"}, "") == ENOENT);
  CHECK(launch({}, "") == EINVAL);
  CHECK(launch({"sh", "-c", "echo \"$1\" > part && mv part done", "sh", "a b"}, dir.string()) == 0);
  for (int i = 0; i < 500 && !fs::exists(dir / "done"); ++i) usleep(10000);
  std::string text;
  std::getline(std::ifstream(dir / "done") >> std::ws, text);
  CHECK(text == "a b");
}

}  // namespace

int main() {
  std::string name = (fs::temp_directory_path() / "nde-test-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  const fs::path dir = name;
  test_command();
  test_parse();
  test_apps(dir / "apps");
  test_settings(dir);
  test_places();
  test_groups(dir);
  test_bookmarks(dir);
  test_bar_places();
  test_colours();
  test_launch(dir);
  fs::remove_all(dir);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
