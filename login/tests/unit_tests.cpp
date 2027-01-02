// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <stdlib.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "channel.hpp"
#include "config.hpp"
#include "look_words.hpp"
#include "picture_size.hpp"
#include "server.hpp"
#include "worker.hpp"

namespace {

namespace fs = std::filesystem;
using namespace std::string_literals;

int failures = 0;

#define CHECK(...)                                                       \
  do {                                                                   \
    if (!(__VA_ARGS__)) {                                                \
      std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
      ++failures;                                                        \
    }                                                                    \
  } while (false)

class Folder {
 public:
  Folder() {
    std::string name = (fs::temp_directory_path() / "nexo-login-XXXXXX").string();
    if (!mkdtemp(name.data())) std::abort();
    path = name;
  }
  ~Folder() { fs::remove_all(path); }
  void write(const std::string &name, const std::string &text) const {
    fs::create_directories((path / name).parent_path());
    std::ofstream(path / name) << text;
  }
  fs::path path;
};

void test_channel() {
  auto [a, b] = nexo::Channel::make();
  CHECK(a.send(nexo::kAnswer, "two\nlines"));
  CHECK(a.send(nexo::kCancel));
  auto first = b.receive(), second = b.receive();
  CHECK(first && first->kind == nexo::kAnswer && first->text == "two\nlines");
  CHECK(second && second->kind == nexo::kCancel && second->text.empty());
  const std::string most(nexo::Channel::kMostText, 'x');
  CHECK(!a.send("k", most + "x"));
  std::thread sender([&a, &most] { CHECK(a.send("k", most)); });
  auto large = b.receive();
  sender.join();
  CHECK(large && large->text == most);
  a.close();
  CHECK(!b.receive() && !b.send("k"));
  std::string secret = "secret";
  nexo::wipe(secret);
  CHECK(secret.empty() && secret.data()[1] == '\0');
}

void test_config() {
  const Folder f;
  f.write("login.conf", "# comment\nServer=/x\nServerArguments=-a  -b c\nTerminal=0\nLeastUserId=500\nHiddenUsers=a,b\nAutoLogin=\n"
                        "Terminal=99\nServer=relative\nGreeterUser=../x\nNonsense=1\n");
  nexo::Config c;
  std::vector<std::string> warnings;
  CHECK(nexo::read_config(f.path / "login.conf", c, warnings));
  CHECK(c.server == "/x" && c.server_arguments == std::vector<std::string>{"-a", "-b", "c"} && c.terminal == 0 && c.least_user == 500);
  CHECK(c.hidden_users == std::vector<std::string>{"a", "b"} && warnings.size() == 4);
  CHECK(!nexo::read_config(f.path / "none", c, warnings));
  for (const char *name : {"anna", "jan.kowalski", "DOM\\anna", "zoë", "a@b"}) CHECK(nexo::good_user_name(name));
  for (const std::string &name : {""s, "-r"s, "a b"s, "../x"s, "."s, "a\nb"s, "a:b"s, "a=b"s, std::string(300, 'x'), "a\0b"s}) CHECK(!nexo::good_user_name(name));
}

void test_sessions() {
  const Folder f;
  f.write("bin/desk", "#!/bin/sh\n");
  fs::permissions(f.path / "bin/desk", fs::perms::owner_all);
  const std::string path = (f.path / "bin").string();
  f.write("a/old.desktop", "[Desktop Entry]\nType=XSession\nName=Old\nExec=desk --one \"two words\"\nTryExec=desk\nDesktopNames=One;Two;\n");
  f.write("a/none.desktop", "[Desktop Entry]\nName=No type\nExec=desk\n");
  f.write("a/gone.desktop", "[Desktop Entry]\nName=Gone\nExec=gone\nTryExec=gone\n");
  f.write("a/hidden.desktop", "[Desktop Entry]\nName=Hidden\nExec=desk\nHidden=true\n");
  f.write("a/broken.desktop", "nothing");
  f.write("b/old.desktop", "[Desktop Entry]\nName=Second\nExec=desk\n");
  const auto found = nexo::find_sessions({f.path / "a", f.path / "b", f.path / "none"}, path);
  CHECK(found.size() == 2);
  if (found.size() != 2) return;
  CHECK(found[0].name == "No type" && found[1].id == "old" && found[1].name == "Old");
  CHECK(found[1].command == std::vector<std::string>{"desk", "--one", "two words"} && found[1].desktops == "One:Two");
  CHECK(nexo::find_program("desk", "/none:" + path) == path + "/desk" && nexo::find_program("gone", path).empty());
  CHECK(nexo::find_program("a/b", path).empty() && nexo::find_program("/a/b", path) == "/a/b");
}

void test_memory() {
  const Folder f;
  const nexo::Memory memory(f.path / "state");
  CHECK(memory.user().empty() && memory.session_of("anna").empty());
  CHECK(memory.remember("anna", "nde") && memory.remember("jan", "xfce"));
  CHECK(memory.user() == "jan" && memory.session_of("anna") == "nde" && memory.session_of("jan") == "xfce" && memory.session_of("a").empty());
}

void test_start() {
  const nexo::Start start{":1", "/a", "nde", "One:Two", "", {"/bin/x", "", "two words"}};
  const nexo::Start again = nexo::Start::from_text(start.to_text());
  CHECK(again.display == ":1" && again.cookie_file == "/a" && again.desktops == "One:Two" && again.channel.empty() && again.command == start.command);
  CHECK(nexo::Start::from_text("").command.empty() && nexo::Start::from_text("a\nb\nc\nd\ne").command.empty());
}

void test_server_arguments() {
  using Words = std::vector<std::string>;
  CHECK(nexo::lasting({}).empty());
  CHECK(nexo::lasting({"-nolisten", "tcp", "-terminate", "-background", "none"}) == Words{"-nolisten", "tcp", "-background", "none"});
  CHECK(nexo::lasting({"-terminate", "10", "-noreset", "-terminate"}) == Words{"-noreset"});
}

void test_look() {
  CHECK(nexo::look_of_settings("") == "light blue round blue waves fill yes");
  CHECK(nexo::look_of_settings("accent=#12abef") == "light #12abef round blue waves fill yes");
  CHECK(nexo::look_of_settings("accent=#12abeg") == "light blue round blue waves fill yes");
  CHECK(nexo::look_of_settings("theme=dark\naccent=violet\nwallpaper-colour=none\ncorners=x y\nother=1") == "dark violet round none waves fill yes");
  const std::string own = "wallpaper=/a/b.png\nwallpaper-fit=tile\nwallpaper-pattern=rings\nlock-picture=/c d.png\nlock-blur=no\n";
  CHECK(nexo::look_of_settings(own) == "light blue round blue rings tile no" && nexo::picture_of_settings(own) == "/a/b.png");
  const std::string other = own + "lock-background=picture\n";
  CHECK(nexo::look_of_settings(other) == "light blue round blue rings fill no" && nexo::picture_of_settings(other) == "/c d.png");
  const std::string hidden = nexo::settings_for_login(other + "lock-at-login=no\n");
  CHECK(nexo::look_of_settings(hidden) == "light blue round blue plain tile no" && nexo::picture_of_settings(hidden).empty());
  CHECK(nexo::settings_for_login(own) == own && nexo::picture_of_settings("wallpaper=../x.png").empty());
  CHECK(nexo::look_of_words("dark #010203 soft red rings tile no") == "dark #010203 soft red rings tile no");
  CHECK(nexo::look_of_words("dark x soft /etc") == "dark blue soft blue waves fill yes");
}

void test_picture_size() {
  const std::string png = "\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\1\2\0\0\0\3"s;
  CHECK(nde::picture_size(png) == std::pair{258U, 3U});
  const std::string jpeg = "\xff\xd8\xff\xe0\0\4ab\xff\xff\xc2\0\x11\x08\1\0\2\0"s;
  CHECK(nde::picture_size(jpeg) == std::pair{512U, 256U});
  for (const std::string &whole : {png, jpeg})
    for (std::size_t i = 0; i < whole.size(); ++i) CHECK(!nde::picture_size(whole.substr(0, i)));
  CHECK(!nde::picture_size("\xff\xd8\xff\xe0\0\0\xff\xe0\0\0\0\0\0\0\0"s) && !nde::picture_size("GIF89a"));
  CHECK(!nde::good_picture("/none"));
}

}  // namespace

int main() {
  test_channel();
  test_config();
  test_sessions();
  test_memory();
  test_start();
  test_server_arguments();
  test_look();
  test_picture_size();
  if (failures) return 1;
  std::puts("all unit tests passed");
}
