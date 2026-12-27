// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "apps.hpp"
#include "launch.hpp"
#include "pins.hpp"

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
  CHECK(default_app("inode/directory", apps) == "web.desktop");
}

void test_pins(const fs::path &dir) {
  const fs::path file = dir / "new/nde/taskbar.conf";
  Pins pins(file);
  CHECK(!pins.load());
  CHECK(pins.set({"a.desktop", "b.desktop"}));
  CHECK(pins.toggle("a.desktop") && pins.toggle("c.desktop"));
  Pins again(file);
  CHECK(again.load() && again.ids() == Words({"b.desktop", "c.desktop"}));
  write(file, "pinned=x\npinned=x\njunk\npinned=\n");
  CHECK(again.load() && again.ids() == Words({"x"}));
  CHECK(!Pins("/proc/none/taskbar.conf").set({"a"}));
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
  test_pins(dir);
  test_launch(dir);
  fs::remove_all(dir);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
