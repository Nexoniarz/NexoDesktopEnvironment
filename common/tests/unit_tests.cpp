// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "apps.hpp"
#include "file_work.hpp"
#include "mime.hpp"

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

void write(const fs::path &file, const std::string &text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

void test_files_to_open() {
  using Words = std::vector<std::string>;
  const App app;
  const std::string file = "/a b/ż%.txt";
  CHECK((split_command("edit --new %f", app, "", file) == Words{"edit", "--new", file}));
  CHECK((split_command("edit %U", app, "", file) == Words{"edit", "file:///a%20b/%C5%BC%25.txt"}));
  CHECK((split_command("edit", app, "", file) == Words{"edit", file}));
  CHECK((split_command("edit %F", app, "") == Words{"edit"}));
  CHECK(split_command("\"edit", app, "", file).empty());
}

void test_types(const fs::path &dir) {
  write(dir / "one/mime/globs2", "# comment\n50:text/x-python:*.py\n80:application/gzip:*.gz\n"
                                 "50:application/x-tar-gz:*.tar.gz\n50:text/x-makefile:makefile\n"
                                 "10:text/wrong:*.py\n50:text/x-c++src:*.C:cs\nbroken\n50:x\n");
  write(dir / "one/mime/generic-icons", "application/gzip:package-x-generic\nbroken\n");
  MimeTypes types;
  types.load({dir / "none", dir / "one"});
  CHECK(types.type_of("/none/A.PY") == "text/x-python");
  CHECK(types.type_of("/none/a.b.tar.gz") == "application/x-tar-gz");
  CHECK(types.type_of("/none/a.gz") == "application/gzip");
  CHECK(types.type_of("/none/Makefile") == "text/x-makefile");
  CHECK(types.type_of("/none/thing") == "application/octet-stream");
  CHECK(types.type_of(dir) == "inode/directory");
  write(dir / "plain", "text");
  write(dir / "data", std::string("a\0b", 3));
  write(dir / "empty", "");
  CHECK(types.type_of(dir / "plain") == "text/plain");
  CHECK(types.type_of(dir / "empty") == "text/plain");
  CHECK(types.type_of(dir / "data") == "application/octet-stream");
  CHECK(types.icons_of("application/gzip")[0] == "application-gzip");
  CHECK(types.icons_of("application/gzip")[1] == "package-x-generic");
  CHECK(types.icons_of("inode/directory") == std::vector<std::string>{"folder"});
}

void test_app_for_type(const fs::path &dir) {
  const auto entry = [](const std::string &name, const std::string &types) {
    return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + name + " %f\nMimeType=" + types + "\n";
  };
  write(dir / "types/applications/edit.desktop", entry("edit", "text/plain;"));
  write(dir / "types/applications/view.desktop", entry("view", "image/png;image/gif;"));
  write(dir / "types/applications/hidden.desktop", entry("hidden", "audio/ogg;") + "NoDisplay=true\n");
  Apps apps;
  apps.load({dir / "types"}, AppContext{});
  const auto id = [&](const char *type) {
    const App *app = app_for_type(type, apps);
    return app ? app->id : std::string();
  };
  CHECK(id("image/gif") == "view.desktop");
  CHECK(id("text/x-python") == "edit.desktop");
  CHECK(id("text/plain") == "edit.desktop");
  CHECK(id("audio/ogg").empty() && id("nonsense").empty());
}

void test_autostart(const fs::path &dir) {
  const std::string start = "[Desktop Entry]\nType=Application\nName=x\nExec=x\n";
  const auto put = [&](const char *folder, const char *name, const std::string &more) {
    write(dir / folder / "autostart" / name, start + more);
  };
  put("user", "off.desktop", "Hidden=true\n");
  put("system", "off.desktop", "");
  put("system", "plain.desktop", "NoDisplay=true\n");  // that is only about menus
  put("system", "gnome.desktop", "OnlyShowIn=GNOME;\n");
  put("system", "not.desktop", "NotShowIn=NDE;\n");
  put("system", "ours.desktop", "OnlyShowIn=GNOME;NDE;\n");
  put("system", "disabled.desktop", "X-GNOME-Autostart-enabled=false\n");
  put("system", "gone.desktop", "TryExec=/none/x\n");
  put("system", "notes.txt", "");
  AppContext context;
  context.desktops = {"NDE"};
  const auto apps = autostart_programs({dir / "user", dir / "system", dir / "none"}, context);
  CHECK(apps.size() == 2 && apps[0].id == "ours.desktop" && apps[1].id == "plain.desktop");
}

std::string content(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

void test_file_work(const fs::path &dir) {
  const fs::path desk = dir / "work", trash = dir / "home/Trash";
  write(desk / "ż 1.txt", "first");
  CHECK(move_to_trash(desk / "ż 1.txt", dir / "home") == 0);
  CHECK(!fs::exists(desk / "ż 1.txt") && content(trash / "files/ż 1.txt") == "first");
  CHECK(content(trash / "info/ż 1.txt.trashinfo")
            .starts_with("[Trash Info]\nPath=" + dir.string() + "/work/%C5%BC%201.txt\nDeletionDate=2"));
  CHECK((fs::status(trash).permissions() & fs::perms::others_all) == fs::perms::none);
  write(desk / "ż 1.txt", "second");
  CHECK(move_to_trash(desk / "ż 1.txt", dir / "home") == 0);
  CHECK(content(trash / "files/ż 1.txt") == "first" && content(trash / "files/ż 1.txt 2") == "second");
  write(trash / "files/x", "without a note");
  write(desk / "x", "new");
  CHECK(move_to_trash(desk / "x", dir / "home") == 0);
  CHECK(content(trash / "files/x") == "without a note" && content(trash / "files/x 2") == "new");
  CHECK(!fs::exists(trash / "info/x.trashinfo"));
  CHECK(move_to_trash(desk / "none", dir / "home") == ENOENT);
  CHECK(!fs::exists(trash / "info/none.trashinfo"));

  write(desk / "a", "a");
  write(desk / "b", "b");
  CHECK(rename_file(desk / "a", "b") == EEXIST && content(desk / "b") == "b");
  for (const char *name : {"", ".", "..", "../a", "/a"}) CHECK(rename_file(desk / "a", name) == EINVAL);
  CHECK(rename_file(desk / "a", "a") == 0 && rename_file(desk / "a", "c") == 0);
  CHECK(content(desk / "c") == "a" && !fs::exists(desk / "a"));
  std::string first = "New", second = "New";
  CHECK(make_folder(desk, first) == 0 && first == "New");
  CHECK(make_folder(desk, second) == 0 && second == "New 2");
  CHECK(fs::is_directory(desk / "New") && fs::is_directory(desk / "New 2"));
  CHECK(make_folder(desk / "none", first) == ENOENT);
}

}  // namespace

int main() {
  // The user's own choices of programs must not matter here.
  std::string name = (fs::temp_directory_path() / "nde-test-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  for (const char *variable : {"XDG_CONFIG_HOME", "XDG_CONFIG_DIRS", "XDG_DATA_HOME", "XDG_DATA_DIRS"})
    setenv(variable, (name + "/none").c_str(), 1);
  test_files_to_open();
  test_types(name);
  test_app_for_type(name);
  test_autostart(name);
  test_file_work(name);
  fs::remove_all(name);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
