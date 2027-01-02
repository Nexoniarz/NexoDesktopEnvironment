// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <span>
#include <cstdint>
#include <vector>
#include <string>

#include <NTK/N_Shared_Image.H>
#include <NTK/N_Theme.H>

#include "flatpak.hpp"
#include "colour_schemes.hpp"
#include "appimage.hpp"
#include "apps.hpp"
#include "batteries.hpp"
#include "colours.hpp"
#include "hidpp.hpp"
#include "icons.hpp"
#include "cues.hpp"
#include "cursor_file.hpp"
#include "colour_profile.hpp"
#include "displays.hpp"
#include "resources.hpp"
#include "entries.hpp"
#include "file_question.hpp"
#include "file_work.hpp"
#include "keyboard_layouts.hpp"
#include "system_info.hpp"
#include "themes.hpp"
#include "weather.hpp"
#include "mime.hpp"
#include "mounts.hpp"
#include "program_entry.hpp"
#include "theme_import.hpp"
#include "senders.hpp"
#include "style_files.hpp"
#include "wallpaper_list.hpp"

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
  CHECK((split_command("web %u", app, "", "http://localhost:631/admin") == Words{"web", "http://localhost:631/admin"}));
  CHECK((split_command("edit %U", app, "", file) == Words{"edit", "file:///a%20b/%C5%BC%25.txt"}));
  CHECK((split_command("edit", app, "", file) == Words{"edit", file}));
  CHECK((split_command("edit %F", app, "") == Words{"edit"}));
  CHECK(split_command("\"edit", app, "", file).empty());
}

void test_addresses(const fs::path &dir) {
  using Files = std::vector<fs::path>;
  CHECK((files_from_addresses("file:///a%20b/%C5%BC\r\n# no\nfile://localhost/c\nfile://other/d\nhttp://x/\nfile:///f%00g") ==
         Files{"/a b/ż", "/c"}));
  CHECK(file_address("/a b/ż%") == "file:///a%20b/%C5%BC%25");
  CHECK(unescape_path("%41%zz%4") == "A%zz%4");
  write(dir / "names/a.txt", "");
  write(dir / "names/a 2.txt", "");
  write(dir / "names/.hidden", "");
  CHECK(free_name(dir / "names", "a.txt") == "a 3.txt");
  CHECK(free_name(dir / "names", "b.txt") == "b.txt");
  CHECK(free_name(dir / "names", ".hidden") == ".hidden 2");
  std::string made = "a.txt";
  CHECK(make_file(dir / "names", made) == 0 && made == "a 3.txt" && fs::is_empty(dir / "names" / made));
  CHECK(make_file(dir / "missing", made) == ENOENT);
  // As long as names can be: the note about it needs more.
  std::string longest;
  while (longest.size() < 254) longest += "ż";
  longest += "x";
  for (const char *text : {"1", "2"}) {
    write(dir / "names" / longest, text);
    CHECK(move_to_trash(dir / "names" / longest, dir / "long") == 0);
  }
  CHECK(std::distance(fs::directory_iterator(dir / "long/Trash/files"), fs::directory_iterator()) == 2);
}

void test_questions_for_files() {
  using Question = nde::FileQuestion;
  Question asked;
  asked.kind = Question::Kind::Save;
  asked.several = true;
  asked.title = "=%s\n--x";
  asked.accept = "Keep";
  asked.name = "-a b.png";
  asked.filters = {{"All", {}}, {"Pic\ttures", {"*.png", "type:image/*"}}};
  asked.filter = 1;
  asked.parent = 0x3c00007;
  asked.where = "/a b/ż";
  std::optional<Question> got;
  bool all = true;
  const std::vector<std::string> options = nde::options_of(asked);
  for (std::size_t i = 0; i + 2 < options.size(); ++i) all = all && nde::read_option(got, options[i]);
  CHECK(all && got && options[options.size() - 2] == "--" && options.back() == "/a b/ż");
  if (!got) return;
  CHECK(got->kind == asked.kind && got->several && got->title == asked.title && got->accept == asked.accept);
  CHECK(got->name == asked.name && got->filter == 1 && got->parent == asked.parent);
  CHECK(got->filters.size() == 2 && got->filters[0].rules.empty() && got->filters[1].name == "Pic tures");
  CHECK(got->filters[1].rules == asked.filters[1].rules);

  std::optional<Question> none;
  for (const char *wrong : {"--title=x", "--choose=all", "--choose"}) CHECK(!nde::read_option(none, wrong));
  for (const char *wrong : {"--filter-at=-1", "--filter-at=", "--parent=0xg", "--several=1", "--other"}) CHECK(!nde::read_option(got, wrong));

  const Question::Filter pictures = asked.filters[1];
  CHECK(nde::fits(pictures, "A.PNG", "") && nde::fits(pictures, "a", "image/webp") && nde::fits({}, "a", ""));
  CHECK(!nde::fits(pictures, "a.txt", "text/plain") && nde::fits({"", {"*.[pP]ng"}}, "a.png", ""));

  const nde::FileAnswer answer{{"/a\nb", "/ż 1"}, 3};
  const nde::FileAnswer back = nde::read_answer(nde::answer_text(answer));
  CHECK(back.files == answer.files && back.filter == 3);
  for (const char *wrong : {"", "filter=1", "filter=x\nfile:///a\n", "file:///a\n"}) CHECK(nde::read_answer(wrong).files.empty());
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
  CHECK(types.type_by_name("/none/a.gz") == "application/gzip");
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
  CHECK(types.patterns_of("text/x-python") == std::vector<std::string>{"*.py"});
  CHECK(types.patterns_of("text/*").size() >= 1 && types.patterns_of("text/x-nothing").empty());
  write(dir / "one/mime/text/x-c.xml", "<?xml?><mime-type type=\"text/x-c\"><comment>C &amp;lt; code</comment>\n"
                                       "<comment xml:lang=\"pl\">kod C &lt;&amp;&gt;</comment></mime-type>");
  write(dir / "one/mime/text/x-broken.xml", "<comment>no end");
  CHECK(types.name_of("text/x-c", "pl_PL.UTF-8") == "kod C <&>");
  CHECK(types.name_of("text/x-c", "C") == "C &lt; code");
  CHECK(types.name_of("text/x-broken", "pl") == "text/x-broken");
  CHECK(types.name_of("text/../x", "pl") == "text/../x");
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

void test_entries(const fs::path &folder) {
  const std::string text = "# mine\n[Default Applications]\ntext/plain=a.desktop\n\n[Added Associations]\ntext/plain=b\n";
  CHECK(with_key(text, "Default Applications", "text/plain", "c") ==
        "# mine\n[Default Applications]\ntext/plain=c\n\n[Added Associations]\ntext/plain=b\n");
  CHECK(with_key(text, "Added Associations", "text/plain", std::nullopt) ==
        "# mine\n[Default Applications]\ntext/plain=a.desktop\n\n[Added Associations]\n");
  CHECK(with_key("", "A", "b", "c") == "[A]\nb=c\n");
  CHECK(with_key("x", "A", "b", std::nullopt) == "x\n");

  const fs::path own = folder / "entries-own", system = folder / "entries-system";
  setenv("XDG_CONFIG_HOME", own.c_str(), 1);
  setenv("XDG_CONFIG_DIRS", system.c_str(), 1);
  fs::create_directories(system / "autostart");
  write(system / "autostart/one.desktop", "[Desktop Entry]\nType=Application\nName=One\nExec=/bin/sh\n");
  AppContext context;
  CHECK(start_entries(context).size() == 1 && start_entries(context)[0].on);
  CHECK(set_start_entry("one.desktop", false));
  CHECK(start_entries(context).size() == 1 && !start_entries(context)[0].on);
  CHECK(start_entries(context)[0].app.name == "One");
  CHECK(autostart_programs(config_folders(), context).empty());
  CHECK(set_start_entry("one.desktop", true) && start_entries(context)[0].on);
  CHECK(!set_start_entry("../one.desktop", true) && !set_start_entry("none.desktop", true));
  CHECK(set_default_app({"text/plain", "text/html"}, "x.desktop"));
  CHECK(content(own / "mimeapps.list").find("text/html=x.desktop;") != std::string::npos);
  const fs::path conf = own / "wm.conf";
  CHECK(!read_key(conf, "general", "focus") && save_key(conf, "general", "focus", "sloppy"));
  CHECK(save_key(conf, "keys", "focus", "x") && read_key(conf, "general", "focus") == "sloppy");
  write(conf, "[general]\n# focus = a\nfocus = click\n");
  CHECK(read_key(conf, "general", "focus") == "click" && !read_key(conf, "keys", "focus"));
  CHECK(!save_key(own, "general", "focus", "x"));  // a folder
  setenv("XDG_CONFIG_HOME", (folder / "none").c_str(), 1);
  setenv("XDG_CONFIG_DIRS", (folder / "none").c_str(), 1);
}

// What the user changes of a program, and that all the rest stays the system's.
void test_program_entries(const fs::path &folder) {
  const fs::path own = folder / "own-data", system = folder / "system-data", entries = own / "applications";
  const char *home = std::getenv("XDG_DATA_HOME"), *others = std::getenv("XDG_DATA_DIRS");
  const std::string home_before = home ? home : "", others_before = others ? others : "";
  setenv("XDG_DATA_HOME", own.c_str(), 1);
  setenv("XDG_DATA_DIRS", system.c_str(), 1);
  AppContext context;
  context.locale = "pl_PL.UTF-8";
  Apps apps;
  const auto get = [&](const char *id) {
    apps.load(data_folders(), context);
    const App *app = apps.get(id);
    return app ? std::optional(*app) : std::nullopt;
  };
  const fs::path of_system = system / "applications/a.desktop";
  const std::string rest = "MimeType=text/plain;\nActions=n;\n\n[Desktop Action n]\nName=New\nExec=sh new\n";
  write(of_system, "[Desktop Entry]\nType=Application\nName=A\nName[pl]=Aa\nGenericName=Letter\nIcon=a\nExec=sh 1 %U\n" + rest);
  auto app = get("a.desktop");
  CHECK(app && app->name == "Aa" && app->comment == "Letter" && !app->changed);
  CHECK(!restore_program(*app));

  ProgramFields wanted = fields_of(*app);
  CHECK(save_program(*app, wanted, context) && !fs::exists(entries / "a.desktop"));  // nothing to save
  wanted.name = "Mój \\ program\nExec=evil";
  wanted.comment = "Opis";
  CHECK(save_program(*app, wanted, context));
  app = get("a.desktop");
  CHECK(app && app->changed && app->name == "Mój \\ program Exec=evil" && app->comment == "Opis");
  CHECK(app->exec == "sh 1 %U" && app->actions.size() == 1 && app->actions[0].name == "New" && app->file == entries / "a.desktop");
  CHECK(former_fields(*app, context).name == "Aa");

  // An update of the program: its new command, and still the user's name.
  write(of_system, "[Desktop Entry]\nType=Application\nName=A2\nIcon=new-icon\nExec=sh 2 %U\n" + rest);
  fs::last_write_time(of_system, fs::file_time_type::clock::now() + std::chrono::seconds(5));
  app = get("a.desktop");
  CHECK(app && app->exec == "sh 2 %U" && app->icon == "new-icon" && app->name.starts_with("Mój"));
  // A second change keeps the first one; going back to what it was takes it out.
  wanted = fields_of(*app);
  wanted.listed = false;
  CHECK(save_program(*app, wanted, context));
  app = get("a.desktop");
  CHECK(app && !app->listed && app->no_display && app->name.starts_with("Mój"));
  CHECK(restore_program(*app) && !fs::exists(entries / "a.desktop"));
  app = get("a.desktop");
  CHECK(app && app->listed && app->name == "A2" && !app->changed);
  // Without the program there is nothing to start.
  wanted.name = "X";
  CHECK(save_program(*app, wanted, context));
  fs::remove(of_system);
  CHECK(!get("a.desktop"));

  // One of the user's own, in a folder below: a link, as some tools make them.
  write(folder / "elsewhere.desktop", "[Desktop Entry]\nType=Application\nName=Mine\nExec=sh\n");
  fs::create_directories(entries / "sub");
  fs::create_symlink(folder / "elsewhere.desktop", entries / "sub/b.desktop");
  app = get("sub-b.desktop");
  CHECK(app.has_value());
  wanted = fields_of(*app);
  wanted.icon = "other";
  CHECK(save_program(*app, wanted, context));
  app = get("sub-b.desktop");
  CHECK(app && app->changed && app->icon == "other" && content(folder / "elsewhere.desktop").find("other") == std::string::npos);
  wanted.name = "Again";
  CHECK(save_program(*app, wanted, context));
  app = get("sub-b.desktop");
  CHECK(app && app->name == "Again" && former_fields(*app, context).name == "Mine");
  CHECK(restore_program(*app) && fs::is_symlink(entries / "sub/b.desktop"));
  app = get("sub-b.desktop");
  CHECK(app && app->name == "Mine" && app->icon.empty() && !app->changed);

  // A new one.
  const auto command = quoted_command("/bin/a $b \"c\" 100%");
  CHECK(command && split_command(*command, App{}, "") == std::vector<std::string>{"/bin/a $b \"c\" 100%"});
  CHECK(!quoted_command("/bin/a\nb"));
  const auto id = add_program({.name = "New", .exec = *command});
  CHECK(id && is_own_program(*id) && !is_own_program("../nexo-program-1.desktop") && !is_own_program("a.desktop"));
  app = get(id->c_str());
  CHECK(app && app->name == "New" && app->command == std::vector<std::string>{"/bin/a $b \"c\" 100%"} && !app->changed);
  wanted = fields_of(*app);
  wanted.comment = "Words";
  CHECK(save_program(*app, wanted, context));
  app = get(id->c_str());
  CHECK(app && app->comment == "Words" && !app->changed);
  CHECK(delete_program(*app) && !get(id->c_str()) && !delete_program(*app));

  const auto back = [](const char *name, const std::string &value) {
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
  };
  back("XDG_DATA_HOME", home_before);
  back("XDG_DATA_DIRS", others_before);
}

void test_terminal(const fs::path &folder) {
  const fs::path data = folder / "terminals", conf = folder / "terminals-conf";
  fs::create_directories(conf);
  setenv("XDG_CONFIG_HOME", conf.c_str(), 1);
  const auto put = [&](const char *id, const char *category) {
    write(data / "applications" / id, std::string("[Desktop Entry]\nType=Application\nName=x\nExec=sh\nCategories=") + category + ";\n");
  };
  AppContext context;
  Apps apps;
  const auto now = [&] {
    apps.load({data}, context);
    const App *app = terminal_app(apps);
    return app ? app->id : std::string();
  };
  put("editor.desktop", "TextEditor");
  CHECK(now().empty());
  put("a.desktop", "TerminalEmulator");
  put("z.desktop", "TerminalEmulator");
  CHECK(now() == "a.desktop");
  put("org.nexodesktop.Terminal.desktop", "TerminalEmulator");
  CHECK(now() == "org.nexodesktop.Terminal.desktop");
  write(conf / "xdg-terminals.list", "# mine\ngone.desktop\n z.desktop:window \na.desktop\n");
  CHECK(now() == "z.desktop");
  CHECK(set_terminal_app("a.desktop") && now() == "a.desktop");
  CHECK(set_terminal_app("z.desktop") && now() == "z.desktop");
  std::ifstream list(conf / "xdg-terminals.list");
  const std::string kept((std::istreambuf_iterator<char>(list)), {});
  CHECK(kept == "z.desktop\na.desktop\n# mine\ngone.desktop\n z.desktop:window \n");
  setenv("XDG_CONFIG_HOME", (folder / "none").c_str(), 1);
}

void test_layouts() {
  const auto all = parse_layouts("! model\n  pc101 Generic\n! layout\n  pl              Polish\n"
                                 "  custom  A user-defined one\n  us\n! variant\n  x  pl: Other\n");
  CHECK(all.size() == 1 && all[0].id == "pl" && all[0].name == "Polish");
  CHECK(parse_layouts("").empty());
}

void test_displays() {
  const DisplayMode large{1, 2560, 1440, 143912}, small{2, 1920, 1080, 60000};
  std::vector<Display> all(2);
  all[0].name = "DP-1";
  all[1].name = "HDMI-1";
  all[0].modes = {large, small};
  all[1].modes = {small};
  const std::string text = "DP-1=2560x1440@143912+1080+0t0ps100;HDMI-1=1920x1080@60000+0+0t90s100";
  CHECK(read_displays(text, all) && displays_text(all) == text);
  CHECK(all[0].primary && all[0].mode == large && all[1].width() == 1080 && all[1].height() == 1920);
  const std::vector<Display> before = all;
  for (const char *wrong : {"", "DP-1=off", "DP-1=off;HDMI-1=off", "DP-1=1x1@1+0+0t0;HDMI-1=off", "DP-1", "a=off;b=off",
                            "DP-1=2560x1440@143912+99999+0t0;HDMI-1=off", "DP-1=2560x1440@143912+0+0t45;HDMI-1=off",
                            "DP-1=2560x1440@143912+0+0t0q;HDMI-1=off", "DP-1=2560x1440@143912+0+0t0s;HDMI-1=off",
                            "DP-1=2560x1440@143912+0+0t0s0;HDMI-1=off", "DP-1=2560x1440@143912+0+0t0s401;HDMI-1=off", "DP-1=2560x1440@143912+-5+0t0;HDMI-1=off"})
    CHECK(!read_displays(wrong, all) && all == before);
  CHECK(read_displays("DP-1=2560x1440@143912+0+0t0p;HDMI-1=off", all) && !all[1].on);
  std::vector<Display> three(3);
  for (Display &d : three) {
    d.on = true;
    d.mode = small;
  }
  three[1].x = 1920;
  three[2].x = 2000;  // over the second one
  three[2].y = 900;
  attach(three, 2);
  CHECK(three[2].x == 1920 && three[2].y == 1080);
  three[2].x = 9000;
  three[2].y = 30;
  attach(three, 2);
  CHECK(three[2].x == 3840 && three[2].y == 0);
  three[2].x = 3840;
  three[2].y = -5000;
  attach(three, 2);
  CHECK(three[2].y == -1080 || three[2].x == 3840);
  const auto same = three;
  attach(three, 2);
  attach(three, 7);
  CHECK(three == same);
  all[0].x = -300;
  all[0].y = 40;
  settle(all);
  CHECK(all[0].x == 0 && all[0].y == 0);
}

void test_scales() {
  std::vector<Display> two(2);
  two[0].name = "a";
  two[1].name = "b";
  two[0].modes = {{1, 3840, 2160, 60000}};
  two[1].modes = {{2, 1920, 1080, 60000}};
  CHECK(read_displays("a=3840x2160@60000+0+0t0ps200;b=1920x1080@60000+3840+0t0", two));
  CHECK(largest_scale(two) == 200 && two[0].width() == 3840 && two[0].height() == 2160);
  CHECK(two[1].scale == 100 && two[1].width() == 3840 && two[1].height() == 2160);  // everything half as large
  two[0].scale = 150;
  two[1].turn = 90;
  settle(two);
  CHECK(two[1].width() == 1620 && two[1].height() == 2880);
  two[1].scale = 175;
  settle(two);
  CHECK(two[0].width() > 4470 && two[0].width() <= 4480 && two[1].width() == 1080);
  two[1].on = false;
  settle(two);
  CHECK(largest_scale(two) == 150 && two[0].width() == 3840);  // nobody to be larger than

  CHECK(scale_of_resources("") == 100 && scale_of_resources("Xft.dpi:\t144\n") == 150);
  CHECK(scale_of_resources("Xft.dpi: 120.0\nx: y\n") == 125);
  for (const char *wrong : {"Xft.dpi: many\n", "Xft.dpi: 0\n", "Xft.dpi: -96\n", "Xft.dpi: 99999999999999\n", "Xft.dpi:\n"})
    CHECK(scale_of_resources(wrong) == 100);
  for (int percent = 25; percent <= 400; percent += 25) CHECK(scale_of_resources(with_scale("a: b\n", percent)) == percent);
  CHECK(with_scale("Xft.dpi: 96\na: b\n", 200) == "a: b\nXft.dpi:\t192\n");
}

std::string big(std::uint32_t value, int bytes = 4) {
  std::string out;
  for (int i = bytes - 1; i >= 0; --i) out += static_cast<char>(value >> (8 * i) & 0xFF);
  return out;
}

// An ICC profile with these parts, and what they need around them.
std::string icc(const std::vector<std::pair<std::string, std::string>> &tags) {
  std::string out(128, '\0');
  out.replace(12, 4, "mntr").replace(16, 4, "RGB ").replace(36, 4, "acsp");
  out += big(static_cast<std::uint32_t>(tags.size()));
  std::size_t at = out.size() + 12 * tags.size();
  for (const auto &[name, data] : tags) {
    out += name + big(static_cast<std::uint32_t>(at)) + big(static_cast<std::uint32_t>(data.size()));
    at += data.size();
  }
  for (const auto &[name, data] : tags) out += data;
  return out;
}

void test_colour_profiles() {
  const std::string old_name = "desc" + big(0) + big(8) + std::string("Monitor\0", 8);
  const std::string new_name = "mluc" + big(0) + big(1) + big(12) + "plPL" + big(8) + big(28) + big(0x017B, 2) + big('a', 2) + big(0xD83D, 2) + big(0xDE00, 2);
  const std::string table = "vcgt" + big(0) + big(0) + big(3, 2) + big(2, 2) + big(2, 2) + big(0, 2) + big(65535, 2) + big(0, 2) + big(60000, 2) + big(100, 2) + big(50000, 2);
  const auto profile = read_colour_profile(icc({{"desc", old_name}, {"vcgt", table}}));
  CHECK(profile && profile->name == "Monitor");
  CHECK(profile && profile->curves[1] == std::vector<std::uint16_t>({0, 60000}) && profile->curves[2] == std::vector<std::uint16_t>({100, 50000}));
  const auto plain = read_colour_profile(icc({{"desc", new_name}}));
  CHECK(plain && plain->name == "Ża😀" && plain->curves[0].empty());

  const std::string bytes = "vcgt" + big(0) + big(0) + big(1, 2) + big(3, 2) + big(1, 2) + std::string("\0\x40\xFF", 3);
  const auto grey = read_colour_profile(icc({{"vcgt", bytes}}));
  CHECK(grey && grey->curves[2] == std::vector<std::uint16_t>({0, 64 * 257, 65535}));
  std::string formula = "vcgt" + big(0) + big(1);
  for (int i = 0; i < 3; ++i) formula += big(2 << 16) + big(0) + big(1 << 15);  // gamma of 2, up to a half
  const auto bent = read_colour_profile(icc({{"vcgt", formula}}));
  CHECK(bent && bent->curves[0].size() == 256 && bent->curves[0].back() == 32768 && bent->curves[0][128] < 8400);

  const auto refused = [](const std::string &calibration) { return !read_colour_profile(icc({{"vcgt", calibration}})); };
  CHECK(refused("vcgt" + big(0) + big(0) + big(1, 2) + big(2, 2) + big(1, 2) + std::string(2, '\0')));  // all dark
  CHECK(refused("vcgt" + big(0) + big(0) + big(1, 2) + big(65535, 2) + big(2, 2) + "abc"));            // shorter than it says
  CHECK(refused("vcgt" + big(0) + big(0) + big(2, 2) + big(2, 2) + big(1, 2) + "abcd"));
  CHECK(refused("vcgt" + big(0) + big(0) + big(1, 2) + big(1, 2) + big(1, 2) + "abcd"));
  CHECK(refused("vcgt" + big(0) + big(7)));
  std::string negative = "vcgt" + big(0) + big(1);
  for (int i = 0; i < 3; ++i) negative += big(0xFFFF0000U) + big(0) + big(1 << 16);
  CHECK(refused(negative));
  std::string printer = icc({});
  printer.replace(12, 4, "prtr");
  CHECK(!read_colour_profile(printer) && !read_colour_profile("") && !read_colour_profile(std::string(200, 'x')));

  // Damaged ones: no more than an answer is asked for, and the sanitizers look on.
  const std::string whole = icc({{"desc", new_name}, {"vcgt", formula}});
  for (std::size_t size = 0; size < whole.size(); ++size) CHECK(!read_colour_profile(whole.substr(0, size)));
  for (std::size_t at = 0; at < whole.size(); ++at)
    for (const char odd : {'\0', '\x7F', '\xFF'}) {
      std::string damaged = whole;
      damaged[at] = odd;
      const auto read = read_colour_profile(damaged);
      CHECK(!read || read->curves[0].size() == read->curves[1].size());
    }

  CHECK(resampled({0, 100}, 5) == std::vector<std::uint16_t>({0, 25, 50, 75, 100}));
  CHECK(resampled({0, 50, 100}, 2) == std::vector<std::uint16_t>({0, 100}));
  CHECK(resampled({1, 2, 3}, 0).empty() && resampled({1, 2, 3}, 1).front() == 3 && resampled({}, 2) == std::vector<std::uint16_t>({0, 0}));
}

void test_kept_profiles(const fs::path &home) {
  setenv("XDG_DATA_HOME", home.c_str(), 1);
  setenv("XDG_DATA_DIRS", (home / "none").c_str(), 1);
  const auto write = [&](const char *name, const std::string &text) {
    fs::create_directories(home);
    std::ofstream(home / name, std::ios::binary) << text;
    return home / name;
  };
  const std::string one = icc({{"desc", "desc" + big(0) + big(3) + "One"}}), two = icc({{"desc", "desc" + big(0) + big(3) + "Two"}});
  const fs::path kept = keep_colour_profile(write("mine.icm", one));
  CHECK(kept == home / "icc" / "mine.icc" && load_colour_profile(kept) == one);
  CHECK(keep_colour_profile(home / "mine.icm") == kept);  // once is enough
  CHECK(keep_colour_profile(write("mine.icm", two)) == home / "icc" / "mine 2.icc");
  CHECK(keep_colour_profile(write("text", "no profile")).empty() && keep_colour_profile(home).empty() && keep_colour_profile(home / "gone").empty());
  CHECK(!load_colour_profile(write("large", std::string(4 * 1024 * 1024 + 1, 'x'))));
  const auto found = find_colour_profiles();
  CHECK(found.size() == 2 && found[0].name == "One" && found[0].file == kept && found[1].name == "Two");
}

void test_weather_places() {
  const WeatherPlace village{49.913522, 20.563938, "Łopuszna Dolna", "powiat bocheński"};
  const std::string text = to_text(village);
  CHECK(text == "49.91;20.56;Łopuszna Dolna;powiat bocheński");
  const auto again = place_from_text(text);
  CHECK(again && again->name == village.name && again->region == village.region && to_text(*again) == text);
  for (const char *wrong : {"", "1;2", "1;2;", "91;2;x", "1;181;x", "nan;2;x", "1,5;2;x", "x;y;z", ";;;", "1e999;1;x"})
    CHECK(!place_from_text(wrong));
  CHECK(to_text({1, 2, "a;b\nc", ""}) == "1.00;2.00;abc;");
  const auto typed = place_from_coordinates(" -50.0614 , 19.9372");
  CHECK(typed && typed->latitude == -50.0614 && typed->name == "-50.06, 19.94");
  CHECK(!place_from_coordinates("Kraków, Polska") && !place_from_coordinates("95, 10"));
  CHECK(places_url("Kąty & x=1", "de").ends_with("q=K%C4%85ty%20%26%20x%3D1&layer=city&layer=locality&layer=district&lang=de"));
  CHECK(!places_url("a", "pl").ends_with("lang=pl"));  // it would be refused

  const auto found = parse_places(R"({"features":[
    {"geometry":{"coordinates":[19.5,49.6]},"properties":{"name":"Zawoja","county":"powiat suski","country":"Polska"}},
    {"geometry":{"coordinates":[19.5,49.6]},"properties":{"name":"Zawoja","county":"powiat suski","country":"Polska"}},
    {"geometry":{"coordinates":["a"]},"properties":{"name":7}}, 5, {}, {"geometry":[],"properties":{}},
    {"geometry":{"coordinates":[500,1]},"properties":{"name":"Nowhere"}}]})");
  CHECK(found && found->size() == 1 && found->at(0).region == "powiat suski, Polska" && found->at(0).latitude == 49.6);
  for (const char *wrong : {"", "[]", "{", "{\"features\":5}", "null"}) CHECK(!parse_places(wrong));
}

void test_forecast() {
  const auto f = parse_forecast(R"({"utc_offset_seconds":3600,
    "current":{"time":1798405200,"temperature_2m":-2.6,"weather_code":71,"is_day":0,"wind_speed_10m":16.1},
    "hourly":{"time":[1,2,3],"temperature_2m":[1,null],"weather_code":"no","is_day":[1,0,1]},
    "daily":{"time":[1],"temperature_2m_max":[1e300],"temperature_2m_min":[-4]}})");
  CHECK(f && !f->now.day && f->now.code == 71 && f->feels == -2.6 && f->utc_offset == 3600);
  CHECK(f && f->hours.size() == 3 && f->hours[1].temperature == 0 && !f->hours[1].day);
  CHECK(f && f->days.size() == 1 && f->days[0].high == 0 && f->days[0].low == -4);
  for (const char *wrong : {"", "{}", "[1]", "{\"current\":{}}", "{\"current\":{\"temperature_2m\":\"1\"}}"})
    CHECK(!parse_forecast(wrong));
  CHECK(temperature_text(-2.6, false) == "-3°" && temperature_text(-2.6, true) == "27°" &&
        temperature_text(-0.2, false) == "0°");
  CHECK(wind_text(16.1, false) == "16 km/h" && wind_text(16.1, true) == "10 mph");
  for (int code = -1; code <= 100; ++code) CHECK(!weather_text(code).empty() && !weather_icons(code, false).empty());
}

void test_system() {
  const std::string release = "NAME=NixOS\nPRETTY_NAME=\"A \\\"B\\\" C\"\nLOGO='x y'\nEMPTY=\nBROKEN=\"\n";
  CHECK(os_release_value(release, "PRETTY_NAME") == "A \"B\" C");
  CHECK(os_release_value(release, "NAME") == "NixOS" && os_release_value(release, "LOGO") == "x y");
  CHECK(os_release_value(release, "EMPTY").empty() && os_release_value(release, "PRETTY").empty());
  CHECK(os_release_value(release, "BROKEN") == "\"");
  CHECK(plain_processor_name("AMD Ryzen 7 5700G with Radeon Graphics") == "AMD Ryzen 7 5700G");
  CHECK(plain_processor_name("Intel(R) Core(TM) i7-8650U CPU @ 1.90GHz") == "Intel Core i7-8650U");
  CHECK(plain_processor_name("AMD Ryzen 9 5950X 16-Core Processor") == "AMD Ryzen 9 5950X");
  CHECK(plain_processor_name("-Core") == "" && plain_processor_name("").empty());
  CHECK(plain_graphics_name("AMD Radeon Graphics (RADV RENOIR)") == "AMD Radeon Graphics");
  CHECK(plain_graphics_name("Intel(R) UHD Graphics 620 (KBL GT2)") == "Intel UHD Graphics 620");
  CHECK(ask_graphics_cards("/nonexistent/program").empty() && ask_graphics_cards("false").empty());
  CHECK(size_text(0) == "0 B" && size_text(48ULL << 30) == "48.0 GiB" && size_text(5ULL << 40) == "5.0 TiB");
  const auto cards = parse_graphics_cards("12884901888\tNVIDIA GeForce\n\nx\ty\n5\n5\t\n-1\tz\n0\tOther\n");
  CHECK(cards.size() == 2 && cards[0].memory == 12884901888 && cards[1].name == "Other");
  const HardwareInfo hardware = read_hardware();
  CHECK(hardware.threads > 0 && hardware.memory > 0 && hardware.disk >= hardware.disk_free);
  CHECK(!read_system().kernel.empty());
}

void test_themes(const fs::path &dir) {
  const fs::path themes = dir / "themes";
  const std::vector<fs::path> files{"B/gtk-3.0/gtk.css", "A/gtk-2.0/gtkrc", "NDE-x/gtk-3.0/gtk.css", "Wm/xfwm4/themerc"};
  for (const fs::path &file : files) {
    fs::create_directories((themes / file).parent_path());
    std::ofstream(themes / file) << "x";
  }
  std::ofstream(themes / "A/index.theme") << "[Icon Theme]\nDirectories=16\n";
  std::ofstream(themes / "B/index.theme") << "[Icon Theme]\nName=Cursors\n";
  std::ofstream(themes / "Wm/index.theme") << "[Icon Theme]\nHidden=true\nDirectories=16\n";
  const std::vector<fs::path> where{themes, dir / "none"};
  const std::vector<std::string> with_gtk = gtk_themes(where), with_icons = icon_themes(where);
  CHECK(with_gtk.size() == 2 && with_gtk[0] == "A" && with_gtk[1] == "B");
  CHECK(with_icons.size() == 1 && with_icons[0] == "A");
}

std::string little(std::initializer_list<unsigned> numbers) {
  std::string out;
  for (const unsigned n : numbers)
    for (int shift = 0; shift < 32; shift += 8) out += static_cast<char>(n >> shift & 0xFFU);
  return out;
}

// Two pictures, of the sizes 24 and 48; each is one dot.
std::string cursor_text() {
  constexpr unsigned kPicture = 0xFFFD0002U;
  std::string out = "Xcur" + little({16, 0x10000, 2, kPicture, 24, 40, kPicture, 48, 80});
  for (const unsigned size : {24U, 48U}) out += little({36, kPicture, size, 1, 1, 1, 0, 0, 0, 0xFF000000U | size});
  return out;
}

void test_cursors(const fs::path &dir) {
  const std::string good = cursor_text();
  const auto read_cursor = [](const std::string &bytes, int size) {
    std::istringstream in(bytes);
    return nde::read_cursor(in, size);
  };
  const auto small = read_cursor(good, 24), large = read_cursor(good, 64);
  CHECK(small && small->width == 1 && small->argb == std::vector<std::uint32_t>{0xFF000018U});
  CHECK(large && large->argb == std::vector<std::uint32_t>{0xFF000030U});
  for (std::size_t length = 0; length < good.size(); ++length) CHECK(!read_cursor(good.substr(0, length), 48));
  // Whatever stands in one of the numbers, nothing outside is read (ASan looks at it).
  for (std::size_t at = 4; at + 4 <= good.size(); at += 4)
    for (const unsigned value : {0U, 1U, 0x7FFFFFFFU, 0x80000000U, 0xFFFFFFFFU, 0xFFFFFFFCU}) {
      std::string bad = good;
      bad.replace(at, 4, little({value}));
      const auto picture = read_cursor(bad, 48);
      CHECK(!picture || picture->argb.size() == 1);
    }
  const fs::path folder = dir / "cursors";
  write(folder / "a/One/cursors/left_ptr", good);
  write(folder / "a/One/index.theme", "[Icon Theme]\nName=Pretty\n");
  write(folder / "a/default/cursors/left_ptr", good);
  write(folder / "a/Icons/index.theme", "[Icon Theme]\nName=Icons\nDirectories=16\n");
  write(folder / "b/One/cursors/left_ptr", "");
  const auto themes = cursor_themes({folder / "a", folder / "b", folder / "none"});
  CHECK(themes.size() == 1 && themes[0].id == "One" && themes[0].name == "Pretty" && themes[0].folder == folder / "a/One");
  CHECK(!themes.empty() && theme_cursor(themes[0], {"none", "left_ptr"}, 24) && !theme_cursor(themes[0], {"none"}, 24));
  // Large ones, with long animations, aren't read as a whole: that took seconds.
  constexpr std::uintmax_t kLarge = std::uintmax_t{1} << 30;  // it takes no space on the disk
  if (themes.empty()) return;
  fs::resize_file(themes[0].folder / "cursors/left_ptr", kLarge);
  CHECK(theme_cursor(themes[0], {"left_ptr"}, 24).has_value());
}

void test_themes_to_import(const fs::path &dir) {
  CHECK(archive_name("/a/My Theme-1.2.tar.gz") == "My Theme-1.2" && archive_name("x.ZIP") == "x");
  CHECK(archive_name("x.txt").empty() && archive_name(".zip").empty());
  const fs::path folder = dir / "import";
  write(folder / "pack-1/Cursor/cursors/left_ptr", "x");
  write(folder / "pack-1/deep/Gtk/gtk-3.0/gtk.css", "x");
  write(folder / "pack-1/Gtk Icons/index.theme", "[Icon Theme]\nDirectories=16\n");
  write(folder / "pack-1/nothing/a", "x");
  const auto found = find_themes_in(folder, "outer");
  CHECK(found.size() == 3);
  CHECK(found.size() == 3 && found[0].cursors && !found[0].gtk && found[1].icons && found[2].gtk && found[2].name == "Gtk");
  const auto whole = find_themes_in(folder / "pack-1/Cursor", "outer");
  CHECK(whole.size() == 1 && whole[0].name == "outer");
  const fs::path cursors = folder / "pack-1/Cursor/cursors";
  fs::create_symlink("left_ptr", cursors / "default");
  fs::create_symlink("../../../../secret", cursors / "out");
  fs::create_symlink("/etc/passwd", cursors / "absolute");
  fs::create_symlink("..", cursors / "up");
  CHECK(make_harmless(folder));
  CHECK(fs::is_symlink(cursors / "default") && fs::is_symlink(cursors / "up"));
  CHECK(!fs::is_symlink(cursors / "out") && !fs::is_symlink(cursors / "absolute"));
}

void test_backgrounds(const fs::path &dir) {
  using Files = std::vector<fs::path>;
  const fs::path folder = dir / "backgrounds";
  for (const char *file : {"b.PNG", "a.jpg", "c.txt", ".d.png", "in/e.jpeg", "in/deep/f.png", "in/deep/er/g.png", ".hidden/h.png"})
    write(folder / file, "x");
  const Files all = pictures_in(folder);
  CHECK((all == Files{folder / "a.jpg", folder / "b.PNG", folder / "in/deep/f.png", folder / "in/e.jpeg"}));
  CHECK(pictures_in(folder, 1).size() == 1 && pictures_in(folder / "none").empty());
  CHECK(next_picture(all, all[3], false, 9) == all[0] && next_picture(all, "/other", false, 9) == all[0]);
  CHECK(next_picture({}, "/a", true, 1).empty() && next_picture({"/a"}, "/a", true, 1) == "/a");
  for (unsigned chance = 0; chance < 10; ++chance) CHECK(next_picture(all, all[1], true, chance) != all[1]);
  const std::map<std::string, std::string> pictures{{"DP-1", "/a b;c=d%.png"}, {"HDMI-1", "/ż"}};
  CHECK(read_monitor_files(monitor_files_text(pictures)) == pictures);
  CHECK(read_monitor_files(";=;=/a;x;y=;z=relative;;").empty());
}

void test_styles(const fs::path &dir) {
  CHECK(style_id("My Theme.theme.json") == "my-theme" && style_id("../żółw!.json") == "w" && style_id(".json") == "json");
  CHECK(style_id("---") == "style" && style_id(std::string(300, 'a')).size() < 100);
  const fs::path folder = dir / "own/ntk/themes";
  write(dir / "one/nice.json", R"({"name": "Nice", "extends": "flat"})");
  write(dir / "two/nice.json", R"({"name": "Nicer", "extends": "flat"})");
  write(dir / "material.json", R"({"extends": "material"})");
  write(dir / "bad.json", "{\n\"extends\": 1}");
  const AddedStyle nice = add_style(dir / "one/nice.json", folder);
  CHECK(nice.id == "nice" && nice.trouble.empty() && fs::exists(folder / "nice.theme.json"));
  CHECK(add_style(dir / "one/nice.json", folder).id == "nice");    // the same again
  CHECK(add_style(dir / "two/nice.json", folder).id == "nice-2");  // another one with its name
  CHECK(add_style(dir / "material.json", folder).id == "material-2");
  const AddedStyle bad = add_style(dir / "bad.json", folder);
  CHECK(bad.id.empty() && bad.trouble.find("line 2") != std::string::npos);
  CHECK(!add_style(dir / "none.json", folder).trouble.empty() && !add_style(dir, folder).trouble.empty());
  write(dir / "huge.json", "{}");
  fs::resize_file(dir / "huge.json", std::uintmax_t{1} << 30);
  CHECK(!add_style(dir / "huge.json", folder).trouble.empty());
  CHECK(!remove_style(dir / "bad.json", folder) && fs::exists(dir / "bad.json"));  // not one of those
  CHECK(!remove_style(folder / "../../../bad.json", folder) && fs::exists(dir / "bad.json"));
  CHECK(remove_style(folder / "nice.theme.json", folder) && !fs::exists(folder / "nice.theme.json"));
}

// A mouse with a cable is known to the kernel only.
void test_charged_batteries() {
  const Battery pad{.id = "/upower/pad", .kind = Battery::Kind::Gamepad, .name = "Pad", .percent = 81};
  const Battery mouse{.id = "/upower/mouse", .kind = Battery::Kind::Mouse, .name = "Mouse", .percent = 40, .charging = true};
  const Battery cable{.id = "hidpp_battery_0", .kind = Battery::Kind::Mouse, .name = "Mouse", .percent = 88, .charging = true};
  CHECK((with_charged({{"pad", pad}}, {cable}) == std::vector<Battery>{cable, pad}));
  CHECK((with_charged({{"hidpp_battery_0", mouse}}, {cable}) == std::vector<Battery>{mouse}));  // once
  CHECK(with_charged({}, {}).empty());
}

// A receiver with a keyboard at 2, whose number of a battery is missing, a mouse of the older kind at 3, and
// one that sleeps at 4.
void test_hidpp() {
  std::vector<std::uint8_t> last;
  HidppReceiver receiver("bolt", [&last](std::span<const std::uint8_t> message) { last.assign(message.begin(), message.end()); });
  std::uint8_t level = 4;
  const auto answer = [&] {
    std::vector<std::uint8_t> out(20);
    out[0] = 0x11;
    std::copy(last.begin() + 1, last.begin() + 4, out.begin() + 1);
    const std::string name = last[1] == 2 ? "POP Keys with a long name" : "Mouse";
    if (last[1] == 1 || last[1] > 4) return receiver.read(std::vector<std::uint8_t>{0x10, last[1], 0x8F, last[2], last[3], 8, 0});
    if (last[1] == 4) return receiver.no_answer();
    if (last[2] == 0 && last[4] == 0x10) out[4] = last[5] == (last[1] == 2 ? 4 : 0) ? 7 : 0;
    else if (last[2] == 0) out[4] = 9;
    else if (last[2] == 7 && last[1] == 2) out[5] = level;
    else if (last[2] == 7) out[4] = 62, out[5] = 50, out[6] = 1;
    else if (last[3] >> 4 == 0) out[4] = static_cast<std::uint8_t>(name.size());
    else if (last[3] >> 4 == 1) std::copy_n(name.begin() + last[4], std::min<std::size_t>(16, name.size() - last[4]), out.begin() + 4);
    else out[4] = last[1] == 2 ? 0 : 3;
    std::vector<std::uint8_t> other = out;  // the answer to another program doesn't count
    other[3] ^= 1;
    receiver.read(other);
    receiver.read(out);
  };
  const auto ask_all = [&] {
    receiver.ask();
    for (int i = 0; i < 100 && receiver.waiting(); ++i) answer();
    CHECK(!receiver.waiting());
  };
  receiver.read(std::vector<std::uint8_t>{0x10, 1, 0x41, 0, 0, 0, 0});  // before anything is asked
  ask_all();
  Battery keys{.id = "bolt/2", .kind = Battery::Kind::Keyboard, .name = "POP Keys with a long name", .percent = 50};
  const Battery mouse{.id = "bolt/3", .kind = Battery::Kind::Mouse, .name = "Mouse", .percent = 62, .charging = true};
  CHECK((receiver.batteries() == std::vector<Battery>{keys, mouse}));
  level = 1;
  ask_all();
  keys.percent = 5;
  keys.low = true;
  CHECK((receiver.batteries() == std::vector<Battery>{keys, mouse}));
  receiver.ask();
  while (receiver.waiting()) receiver.no_answer();
  CHECK(receiver.batteries().size() == 2);  // asleep, not gone
}

void test_colours_of_ones_own() {
  CHECK(read_rgb("#1d8cf0") == 0x1D8CF0U && read_rgb("#000000") == 0U);
  for (const char *wrong : {"", "#", "1d8cf0", "#1d8cf", "#1d8cf00", "#1D8CF0", "#1d8cfg", "blue"}) CHECK(!read_rgb(wrong));
}

// Too loud, cut off or without an end, they would hurt or crackle.
void test_cues() {
  constexpr int kLoudest = 30000, kQuietest = 14000, kSilent = 100;  // of 32767
  for (const Cue cue : kCues) {
    const std::vector<std::int16_t> samples = cue_samples(cue);
    CHECK(!samples.empty() && samples.size() < 2 * kCueRate && *cue_name(cue));
    int most = 0;
    for (const std::int16_t sample : samples) most = std::max(most, std::abs(int{sample}));
    CHECK(most > kQuietest && most < kLoudest);  // also heard when the volume is at a half
    CHECK(!samples.empty() && std::abs(int{samples.front()}) < kSilent && std::abs(int{samples.back()}) < kSilent);
  }
}

void test_senders() {
  CHECK(sender_key("org.kde.kate", "Kate") == "org.kde.kate" && sender_key("org.kde.kate.desktop", "") == "org.kde.kate");
  CHECK(sender_key("/usr/share/applications/a.desktop", "") == "a" && sender_key("", "My program") == "My program");
  CHECK(sender_key("", "").empty() && sender_key(std::string(300, 'x'), "").empty());
  const std::set<std::string> keys{"a;b=c", "org.kde.kate", "żółć 100%"};
  CHECK(read_muted(muted_text(keys)) == keys && muted_text({}).empty() && read_muted(";;").empty());
  CHECK(muted_text(keys).find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.;/%~") == std::string::npos);
  std::vector<Sender> all{{"a=b\nc", "A = B"}, {"x", ""}};
  CHECK(save_senders(all) && read_senders() == all);
  for (int i = 0; i < 200; ++i) all.push_back({std::to_string(i), "n"});
  CHECK(save_senders(all) && read_senders().size() == 100 && read_senders().back().key == "199");
}

void test_mounted_folders() {
  const std::vector<std::string> own{"rw", "user_id=1000"}, others{"rw", "user_id=0"};
  const std::vector<Mount> all{{"/dev/sda1", "/", "ext4", {"rw"}},
                               {"/data/locked", "/home/x/Open", "fuse.gocryptfs", own},
                               {"nas:/music", "/home/x/nas", "fuse.sshfs", own},
                               {"portal", "/run/user/1000/doc", "fuse.portal", own},
                               {"gvfsd-fuse", "/run/user/1000/gvfs", "fuse.gvfsd-fuse", own},
                               {"Krita", "/tmp/.mount_KritaAb", "fuse.Krita.AppImage", own},
                               {"/other", "/home/y/Open", "fuse.gocryptfs", others},
                               {"/data/newer", "/home/x/Open", "fuse.cryfs", own}};
  const std::vector<Mount> found = folders_of_people(all, 1000, "/run/user/1000");
  CHECK(found.size() == 2);
  CHECK(found.size() == 2 && found[0].place == "/home/x/nas" && is_far_type(found[0].type) && !is_encrypted_type(found[0].type));
  CHECK(found.size() == 2 && found[1].source == "/data/newer" && is_encrypted_type(found[1].type) && !is_far_type(found[1].type));
  CHECK(short_type("fuse.gocryptfs") == "gocryptfs" && short_type("ext4") == "ext4");
}

// A header of 64 bits, little or big endian: its section table ends where the folder begins.
std::string appimage_start(bool little) {
  constexpr std::size_t kHeader = 64;
  std::string out(kHeader, '\0');
  out.replace(0, 4, "\x7f" "ELF");
  out[4] = 2;
  out[5] = little ? 1 : 2;
  out.replace(8, 3, "AI\2");
  const auto put = [&](std::size_t at, std::size_t length, unsigned value) {
    for (std::size_t i = 0; i < length; ++i) out[little ? at + i : at + length - 1 - i] = static_cast<char>(i < 4 ? value >> (8 * i) & 0xff : 0);
  };
  put(0x28, 8, 64);   // where the sections are,
  put(0x3A, 2, 64);   // how large each is,
  put(0x3C, 2, 2);    // and how many
  return out + std::string(128, 'x') + "hsqs and the rest";
}

void test_appimages(const fs::path &dir) {
  const fs::path file = dir / "appimages" / "Krita-5.2.2-x86_64.AppImage", other = dir / "appimages" / "note.AppImage";
  for (const bool little : {true, false}) {
    write(file, appimage_start(little));
    CHECK(is_appimage(file));
    CHECK(packed_folder(file) == 192U);
  }
  write(other, "not a program");
  CHECK(!is_appimage(other) && !packed_folder(other) && !is_appimage(dir / "none"));
  write(other, "\x7f" "ELF");  // cut off
  CHECK(is_appimage(other) && !packed_folder(other));
  CHECK(!may_run(file) && allow_to_run(file) && may_run(file));
  CHECK(!allow_to_run(dir / "none"));

  const auto text = appimage_entry(file, std::nullopt, {});
  CHECK(text && text->find("\nName=Krita\n") != std::string::npos);
  CHECK(text && text->find("\"" + file.string() + "\"") != std::string::npos);
  CHECK(!appimage_entry("/tmp/a\nExec=rm.AppImage", std::nullopt, {}) && !appimage_entry("/tmp/$(x).AppImage", std::nullopt, {}));

  const fs::path inside = dir / "unpacked";
  write(inside / "krita.desktop", "[Desktop Entry]\nType=Application\nName=Krita paints\nExec=krita %F\nIcon=krita\n");
  write(inside / "krita.png", "small");
  write(dir / "secret.png", "outside");
  fs::create_symlink(dir / "secret.png", inside / ".DirIcon");
  const Unpacked found = look_into(inside, AppContext{});
  CHECK(found.app && found.app->name == "Krita paints");
  CHECK(found.icon.filename() == "krita.png");
}

void test_colour_schemes(const fs::path &dir) {
  for (const ColourScheme &scheme : ready_schemes()) {
    CHECK(scheme.readable());
    CHECK(read_scheme(scheme_text(scheme)) == scheme);
    std::string why;
    const std::unique_ptr<N_Theme> theme(N_Theme::parse(scheme_text(scheme).c_str(), &why));
    CHECK(theme && why.empty());
    if (!theme) continue;
    CHECK(theme->role(RELIEF_GROUND, scheme.is_dark() ? RELIEF_DARK : RELIEF_LIGHT, false, 0) == scheme.window);
  }
  ColourScheme mine{"Moje \"kolory\" ą", 0x101010, 0x202020, 0x000000, 0x303030, 0xffffff, 0xff8800};
  CHECK(mine.is_dark() && mine.readable());
  const std::string id = scheme_id(mine);
  CHECK(is_scheme_id(id) && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos);
  CHECK(read_scheme(scheme_text(mine))->name == "Moje  kolory  ą");
  const fs::path folder = dir / "schemes";
  CHECK(save_scheme(folder, mine) && schemes_in(folder).size() == 1 && schemes_in(folder)[0].id == id);
  write(folder / "colours-broken.theme.json", "{");
  write(folder / "other.theme.json", "{}");
  CHECK(schemes_in(folder).size() == 1);
  remove_scheme(folder, "other");
  CHECK(fs::exists(folder / "other.theme.json"));
  remove_scheme(folder, id);
  CHECK(schemes_in(folder).empty());
  mine.accent = 1;
  CHECK(scheme_id(mine) != id);  // programs look again
  mine.text = 0x333333;
  CHECK(!mine.readable());
  CHECK(!read_scheme("") && !read_scheme("{\"name\": \"a\"}"));
  const auto kde = read_kde_scheme("[General]\r\nName=Breeze\n[Colors:Button]\nBackgroundNormal=252, 252,252\n[Colors:Window]\nBackgroundNormal=239,240,241\n"
                                   "ForegroundNormal=#232629\n[Colors:View]\nBackgroundNormal=255,255,255,255\n[Colors:Selection]\nBackgroundNormal=61,174,233\n");
  CHECK(kde && kde->name == "Breeze" && kde->window == 0xeff0f1 && kde->text == 0x232629 && kde->field == 0xffffff && kde->accent == 0x3daee9);
  CHECK(kde && kde->panel == 0xf5f6f6);
  CHECK(!read_kde_scheme("[Colors:Window]\nBackgroundNormal=1,2,3\n") && !read_kde_scheme("[Colors:View]\nBackgroundNormal=999,2,3\n"));
}

}  // namespace

void test_flatpak() {
  CHECK(is_flatpak_id("org.gnome.Calculator"));
  CHECK(is_flatpak_id("io.github.yesser_studios.Yesser-Calculator"));
  for (const char *wrong : {"", "calc", "a.b", "-a.b.c", "--user.b.c", "a.b.c ", "a/b.c.d", ".a.b.c", "a.b.c."}) CHECK(!is_flatpak_id(wrong));
  const auto found = read_store(
      "a.b.C\tC\tDoes things\t1.0\tstable\tflathub,other\n"
      "a.b.C\tAgain\tx\t1\tbeta\tflathub\n"  // there once is enough
      "a.b.D\t\tNo name\t\tstable\tflathub\r\n"
      "a.b.E\tE\tx\t1\tstable\t--user\n"
      "No matches found\n");
  CHECK(found.size() == 2);
  CHECK((found[0] == StoreProgram{"a.b.C", "C", "Does things", "1.0", "stable", "flathub"}));
  CHECK(found[1].name == "a.b.D" && found[1].remote == "flathub");
  const auto details = read_store_details("\nC - Does: things\n\n       Version: 51.1\n Download Size: 2.0 MB\n      Date: 2026-10-12 11:33:26 +0000\nEmpty: \n");
  CHECK(details.at("Version") == "51.1" && details.at("Download Size") == "2.0 MB");
  CHECK(details.at("Date") == "2026-10-12 11:33:26 +0000");
  CHECK(!details.contains("Empty"));
}

// An entry may name a picture by its path. Each size is one of its own.
void test_icons_from_files(const fs::path &dir) {
  constexpr int kSide = 8, kSmall = 20, kLarge = 48;
  const fs::path file = dir / "icon.ppm";
  write(file, "P6\n8 8\n255\n" + std::string(static_cast<std::size_t>(kSide * kSide * 3), 'x'));
  N_Image *const small = find_icon(file.string(), kSmall), *const large = find_icon(file.string(), kLarge);
  CHECK(small && large && small != large);
  CHECK(small && small->w() == kSmall && small->h() == kSmall);
  CHECK(large && large->w() == kLarge && large->h() == kLarge);
  CHECK(find_icon(file.string(), kSmall) == small);
}

int main() {
  test_flatpak();
  // The user's own choices of programs must not matter here.
  std::string name = (fs::temp_directory_path() / "nde-test-XXXXXX").string();
  if (!mkdtemp(name.data())) return 1;
  for (const char *variable : {"XDG_CONFIG_HOME", "XDG_CONFIG_DIRS", "XDG_DATA_HOME", "XDG_DATA_DIRS"})
    setenv(variable, (name + "/none").c_str(), 1);
  n_register_images();
  test_icons_from_files(name);
  test_files_to_open();
  test_questions_for_files();
  test_addresses(name);
  test_types(name);
  test_app_for_type(name);
  test_autostart(name);
  test_file_work(name);
  test_themes(name);
  test_cursors(name);
  test_themes_to_import(name);
  test_backgrounds(name);
  test_entries(name);
  test_colour_schemes(name);
  test_appimages(name);
  test_mounted_folders();
  test_layouts();
  test_terminal(name);
  test_program_entries(name);
  test_displays();
  test_scales();
  test_colour_profiles();
  test_weather_places();
  test_forecast();
  test_system();
  setenv("XDG_CONFIG_HOME", (name + "/config").c_str(), 1);
  test_senders();
  test_cues();
  test_charged_batteries();
  test_hidpp();
  test_colours_of_ones_own();
  test_styles(fs::path(name) / "styles");
  test_kept_profiles(fs::path(name) / "kept profiles");
  fs::remove_all(name);
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
