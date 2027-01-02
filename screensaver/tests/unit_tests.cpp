// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "saver_list.hpp"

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

void write(const fs::path &file, const std::string &text, bool program = false) {
  fs::create_directories(file.parent_path());
  std::ofstream(file) << text;
  if (program) fs::permissions(file, fs::perms::owner_all);
}

void test_descriptions() {
  const auto good = read_description("<?xml version=\"1.0\"?>\n<screensaver name=\"glmatrix\" _label=\"GLMatrix\" gl=\"yes\">\n <command/>");
  CHECK(good && good->program == "glmatrix" && good->label == "GLMatrix");
  const auto plain = read_description("<screensaver name=\"a\">");
  CHECK(plain && plain->label == "a");
  for (const char *bad : {"", "<screensaver ", "<screensaver name=\"a", "<screensaver name=\"a>", "<screensaver name=\"../a\">", "<screensaver name=\"..\">", "<screensaver _label=\"a\">"})
    CHECK(!read_description(bad));
}

void test_lists(const fs::path &dir) {
  const fs::path share = dir / "usr/share";
  write(share / "xscreensaver/config/b.xml", "<screensaver name=\"b\" _label=\"Bees\">");
  write(share / "xscreensaver/config/a.xml", "<screensaver name=\"a\" _label=\"Ants\">");
  write(share / "xscreensaver/config/gone.xml", "<screensaver name=\"gone\">");
  write(dir / "usr/libexec/xscreensaver/a", "#!/bin/sh\n", true);
  write(dir / "usr/lib/xscreensaver/b", "#!/bin/sh\n", true);
  write(dir / "usr/libexec/xscreensaver/gone", "not a program");
  const auto theirs = xscreensavers({dir / "none", share, share});
  CHECK(theirs.size() == 2 && theirs[0] == (Saver{"xscreensaver:a", "Ants", dir / "usr/libexec/xscreensaver/a"}) && theirs[1].name == "Bees");
  CHECK(xscreensavers({fs::path(share.string() + "/")}).size() == 2);

  const fs::path own = dir / "own";
  const fs::path program = dir / "my saver";
  write(program, "#!/bin/sh\n", true);
  CHECK(add_saver(own, program) == "own:my saver" && add_saver(own, program) == "own:my saver");
  CHECK(add_saver(own, dir / "usr/libexec/xscreensaver/gone").empty() && add_saver(own, dir / "none").empty());
  const auto mine = savers_in(own);
  CHECK(mine.size() == 1 && mine[0].id == "own:my saver" && mine[0].name == "my saver");
  fs::remove(program);
  CHECK(savers_in(own).empty());
  CHECK(saver_by_id("").id.empty() && saver_by_id("stars").id == "stars" && saver_by_id("own:none").id == kFirstScene);
}

void test_settings(const fs::path &dir) {
  const SaverSettings none = read_saver_settings(dir / "missing");
  CHECK(none.id == kFirstScene && none.after == kSaverAfter && none.pictures.empty());
  write(dir / "settings.conf", "screensaver=clock\nscreensaver-after=0\nscreensaver-pictures=/a b\n");
  const SaverSettings some = read_saver_settings(dir / "settings.conf");
  CHECK(some.id == "clock" && some.after == 0 && some.pictures == "/a b");
  write(dir / "settings.conf", "screensaver=\nscreensaver-after=-1\n");
  const SaverSettings off = read_saver_settings(dir / "settings.conf");
  CHECK(off.id.empty() && off.after == kSaverAfter);
}

}  // namespace

int main() {
  std::string name = (fs::temp_directory_path() / "nde-savers-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  setenv("XDG_DATA_HOME", (fs::path(name) / "data").c_str(), 1);
  test_descriptions();
  test_lists(name);
  test_settings(name);
  fs::remove_all(name);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
