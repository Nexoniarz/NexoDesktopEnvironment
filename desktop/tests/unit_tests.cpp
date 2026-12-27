// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "files.hpp"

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

void test_folder(const fs::path &dir) {
  const auto folder = [&](const std::string &text) {
    write(dir / "user-dirs.dirs", text);
    return desktop_folder(dir / "user-dirs.dirs", "/home/x");
  };
  CHECK(desktop_folder(dir / "none", "/home/x") == "/home/x/Desktop");
  CHECK(folder("# a\nXDG_DESKTOP_DIR=\"$HOME/Pulpit\"\n") == "/home/x/Pulpit");
  CHECK(folder("XDG_DESKTOP_DIR=\"$HOME/Pulpit/\"\n") == "/home/x/Pulpit");
  CHECK(folder("XDG_DESKTOP_DIR=\"/data/d\"\n") == "/data/d");
  CHECK(!folder("XDG_DESKTOP_DIR=\"$HOME/\"\n"));
  CHECK(!folder("XDG_DESKTOP_DIR=\"$HOME\"\n"));
  CHECK(folder("XDG_DESKTOP_DIR=\"$HOMELESS\"\nXDG_DESKTOP_DIR=\"\nXDG_DESKTOP_DIR=x\n") ==
        "/home/x/Desktop");
}

void test_list(const fs::path &dir) {
  const std::string entry = "[Desktop Entry]\nType=Application\nName=Program\nIcon=i\nExec=run\n";
  const fs::path desk = dir / "desk", data = dir / "data";
  write(desk / "b.txt", "x");
  write(desk / ".hidden", "x");
  write(desk / "old.txt~", "x");
  write(desk / "downloaded.desktop", entry);
  write(desk / "mine.desktop", entry);
  fs::permissions(desk / "mine.desktop", fs::perms::owner_exec, fs::perm_options::add);
  write(data / "applications/linked.desktop", entry);
  fs::create_symlink(data / "applications/linked.desktop", desk / "linked.desktop");
  write(dir / "data-other/applications/x.desktop", entry);  // begins with the same letters
  fs::create_symlink(dir / "data-other/applications/x.desktop", desk / "other.desktop");
  fs::create_symlink("/none/gone", desk / "broken");
  write(desk / "z-folder/file", "x");
  const auto list = list_files(desk, MimeTypes(), {dir / "none", data}, AppContext{});
  const auto find = [&](const char *file) -> const Entry * {
    for (const Entry &e : list)
      if (e.path.filename() == file) return &e;
    return nullptr;
  };
  CHECK(list.size() == 7 && list[0].name == "z-folder" && list[0].folder);
  CHECK(!find(".hidden") && !find("old.txt~"));
  CHECK(find("broken") && !find("broken")->app.has_value());
  CHECK(find("mine.desktop")->app.has_value() && find("mine.desktop")->name == "Program");
  CHECK(find("linked.desktop")->app.has_value());
  CHECK(!find("other.desktop")->app.has_value());
  CHECK(!find("downloaded.desktop")->app.has_value() && find("downloaded.desktop")->name == "downloaded.desktop");
  CHECK(list_files(dir / "none", MimeTypes(), {}, AppContext{}).empty());
}

}  // namespace

int main() {
  std::string name = (fs::temp_directory_path() / "nde-test-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  test_folder(name);
  test_list(name);
  fs::remove_all(name);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
