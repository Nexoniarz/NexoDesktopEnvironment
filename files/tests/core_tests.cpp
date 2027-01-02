// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The work with files, in a folder of its own that goes away at the end.
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "addresses.hpp"
#include "details.hpp"
#include "discovery.hpp"
#include "file_work.hpp"
#include "listing.hpp"
#include "options.hpp"
#include "work.hpp"

namespace {

namespace fs = std::filesystem;
using nexo::Clash;
using nexo::Work;

int failures = 0;

void check(bool ok, int line, const char *what) {
  if (ok) return;
  ++failures;
  std::printf("line %d: %s\n", line, what);
}
#define CHECK(...) check(static_cast<bool>(__VA_ARGS__), __LINE__, #__VA_ARGS__)

void write(const fs::path &file, const std::string &text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string content(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  return in ? std::string{std::istreambuf_iterator<char>(in), {}} : "(none)";
}

class Place {
 public:
  Place() {
    std::string name = (fs::temp_directory_path() / "nexo-files-XXXXXX").string();
    if (!mkdtemp(name.data())) std::abort();
    root = name;
    fs::create_directories(root / "to");
  }
  ~Place() {
    std::error_code error;
    fs::remove_all(root, error);
  }
  Place(const Place &) = delete;
  Place &operator=(const Place &) = delete;

  // Undoes the work, or does it again.
  nexo::Outcome go(Work::Kind kind, const std::vector<nexo::Change> &changes) {
    nexo::Progress progress;
    return nexo::do_work({kind, {}, {}, Clash::Skip, root / "data", false, false, changes}, progress);
  }
  nexo::Outcome run(Work::Kind kind, std::vector<fs::path> files, Clash clash = Clash::Skip, fs::path folder = {}) {
    nexo::Progress progress;
    return nexo::do_work({kind, std::move(files), folder.empty() ? root / "to" : folder, clash, root / "data"}, progress);
  }
  fs::path root;
};

void test_copy() {
  Place p;
  const std::string big(3 * 1024 * 1024 + 7, 'x');
  write(p.root / "a/one", big);
  write(p.root / "a/sub/two", "2");
  chmod((p.root / "a/sub/two").c_str(), 04750);
  fs::create_symlink("nowhere", p.root / "a/link");
  mkfifo((p.root / "a/pipe").c_str(), 0600);
  const auto out = p.run(Work::Kind::Copy, {p.root / "a"});
  CHECK(out.failed.empty() && out.made.size() == 1);
  CHECK(content(p.root / "to/a/one") == big && content(p.root / "to/a/sub/two") == "2");
  CHECK(fs::read_symlink(p.root / "to/a/link") == "nowhere");
  CHECK(fs::is_fifo(p.root / "to/a/pipe"));
  CHECK(fs::last_write_time(p.root / "to/a/one") == fs::last_write_time(p.root / "a/one"));
  struct stat info {};
  CHECK(stat((p.root / "to/a/sub/two").c_str(), &info) == 0 && (info.st_mode & 07777) == 0750);
}

void test_clashes() {
  Place p;
  write(p.root / "x.txt", "new");
  write(p.root / "to/x.txt", "old");
  CHECK(nexo::clashes({Work::Kind::Copy, {p.root / "x.txt"}, p.root / "to", Clash::Skip, {}}).size() == 1);
  p.run(Work::Kind::Copy, {p.root / "x.txt"});
  CHECK(content(p.root / "to/x.txt") == "old");
  p.run(Work::Kind::Copy, {p.root / "x.txt"}, Clash::KeepBoth);
  CHECK(content(p.root / "to/x 2.txt") == "new" && content(p.root / "to/x.txt") == "old");
  p.run(Work::Kind::Move, {p.root / "x.txt"}, Clash::Replace);
  CHECK(content(p.root / "to/x.txt") == "new" && !fs::exists(p.root / "x.txt"));
  CHECK(content(p.root / "data/Trash/files/x.txt") == "old");  // not lost
  // In its own folder a copy gets a number, and a move does nothing.
  p.run(Work::Kind::Copy, {p.root / "to/x.txt"}, Clash::Replace);
  CHECK(content(p.root / "to/x 3.txt") == "new");
  p.run(Work::Kind::Move, {p.root / "to/x.txt"}, Clash::Replace);
  CHECK(content(p.root / "to/x.txt") == "new");
}

void test_into_itself() {
  Place p;
  write(p.root / "a/b/file", "1");
  for (const auto kind : {Work::Kind::Copy, Work::Kind::Move}) {
    const auto out = p.run(kind, {p.root / "a"}, Clash::KeepBoth, p.root / "a/b");
    CHECK(out.failed.size() == 1 && out.failed[0].second == EINVAL);
  }
  // Through a link too, and what holds the file is not thrown away for it.
  fs::create_directory_symlink(p.root / "a/b", p.root / "way");
  CHECK(p.run(Work::Kind::Copy, {p.root / "a"}, Clash::KeepBoth, p.root / "way").failed.size() == 1);
  write(p.root / "c/c/file", "2");
  CHECK(p.run(Work::Kind::Move, {p.root / "c/c"}, Clash::Replace, p.root).failed.size() == 1);
  CHECK(content(p.root / "c/c/file") == "2" && content(p.root / "a/b/file") == "1");
}

void test_failures() {
  Place p;
  CHECK(p.run(Work::Kind::Copy, {p.root / "missing"}).failed.at(0).second == ENOENT);
  CHECK(p.run(Work::Kind::Copy, {"/"}).failed.at(0).second == EINVAL);
  if (geteuid() == 0) return;  // root may read all
  write(p.root / "a/good", "1");
  write(p.root / "a/secret", "2");
  chmod((p.root / "a/secret").c_str(), 0);
  const auto out = p.run(Work::Kind::Copy, {p.root / "a"});
  CHECK(out.failed.size() == 1 && out.failed[0].second == EACCES);
  CHECK(content(p.root / "to/a/good") == "1" && !fs::exists(p.root / "to/a/secret"));
}

// Another disk, if this computer has one there.
void test_other_disk() {
  Place p;
  std::string other = "/dev/shm/nexo-files-XXXXXX";
  struct stat here {}, there {};
  if (stat("/dev/shm", &there) != 0 || stat(p.root.c_str(), &here) != 0 || here.st_dev == there.st_dev ||
      !mkdtemp(other.data())) {
    std::puts("skipped: there is no second disk at /dev/shm");
    return;
  }
  write(p.root / "a/sub/file", "1");
  const auto out = p.run(Work::Kind::Move, {p.root / "a"}, Clash::Skip, other);
  CHECK(out.failed.empty() && content(fs::path(other) / "a/sub/file") == "1" && !fs::exists(p.root / "a"));
  if (geteuid() != 0) {
    write(p.root / "b/secret", "2");
    chmod((p.root / "b/secret").c_str(), 0);
    p.run(Work::Kind::Move, {p.root / "b"}, Clash::Skip, other);
    CHECK(fs::exists(p.root / "b/secret"));  // not all of it is there, so it stays here
  }
  // It has a trash of its own, which goes away again if it wasn't there.
  const fs::path trash = "/dev/shm/.Trash-" + std::to_string(geteuid());
  const bool was_there = fs::exists(trash);
  const auto thrown = p.run(Work::Kind::Trash, {fs::path(other) / "a"});
  CHECK(thrown.failed.empty() && thrown.changes.size() == 1 && fs::is_empty(p.root / "data/Trash/info"));
  if (thrown.changes.size() == 1) {
    const fs::path file = thrown.changes[0].to;
    CHECK(file.parent_path() == trash / "files" && nde::original_place(file) == fs::path(other) / "a");
    CHECK(content(nde::trash_note(file)).find("Path=nexo-files-") != std::string::npos);  // from the top of the disk
    const nde::MimeTypes types;
    const auto listed = nexo::list_trash(nde::trashes_of_disk("/dev/shm"), types).items;
    CHECK(std::ranges::find(listed, fs::path(other) / "a", &nexo::Item::original) != listed.end());
    CHECK(p.go(Work::Kind::Undo, thrown.changes).failed.empty() && content(fs::path(other) / "a/sub/file") == "1");
    CHECK(!fs::exists(nde::trash_note(file)));
  }
  if (!was_there) fs::remove_all(trash);
  // Undone and done again also between the disks.
  CHECK(p.go(Work::Kind::Undo, out.changes).failed.empty() && content(p.root / "a/sub/file") == "1");
  CHECK(!fs::exists(fs::path(other) / "a") && p.go(Work::Kind::Redo, out.changes).failed.empty());
  CHECK(content(fs::path(other) / "a/sub/file") == "1" && !fs::exists(p.root / "a"));
  fs::remove_all(other);
}

void test_stop() {
  Place p;
  write(p.root / "a/file", "1");
  nexo::Progress progress;
  progress.stop = true;
  const auto out = nexo::do_work({Work::Kind::Copy, {p.root / "a"}, p.root / "to", Clash::Skip, {}}, progress);
  CHECK(out.stopped && out.made.empty() && fs::is_empty(p.root / "to"));
}

void test_trash() {
  Place p;
  const nde::MimeTypes types;
  CHECK(nexo::list_trash({p.root / "data/Trash"}, types).items.empty());
  write(p.root / "ż %41.txt", "1");
  write(p.root / "gone.txt", "2");
  p.run(Work::Kind::Trash, {p.root / "ż %41.txt", p.root / "gone.txt"});
  auto listing = nexo::list_trash({p.root / "data/Trash"}, types);
  CHECK(listing.items.size() == 2);
  nexo::sort_items(listing.items, nexo::Sort::Name, false);
  const auto item = std::ranges::find(listing.items, "ż %41.txt", &nexo::Item::name);
  if (item == listing.items.end()) return CHECK(false);
  CHECK(item->original == p.root / "ż %41.txt" && item->time > 1'700'000'000);
  write(p.root / "ż %41.txt", "another");
  CHECK(p.run(Work::Kind::Restore, {item->path}).failed.at(0).second == EEXIST);
  CHECK(content(p.root / "ż %41.txt") == "another");
  fs::remove(p.root / "ż %41.txt");
  CHECK(p.run(Work::Kind::Restore, {item->path}).failed.empty() && content(p.root / "ż %41.txt") == "1");
  p.run(Work::Kind::Delete, {p.root / "data/Trash/files/gone.txt"});
  CHECK(fs::is_empty(p.root / "data/Trash/files") && fs::is_empty(p.root / "data/Trash/info"));
}

void test_undo() {
  Place p;
  write(p.root / "x.txt", "new");
  write(p.root / "y.txt", "y");
  write(p.root / "to/x.txt", "old");
  const auto copied = p.run(Work::Kind::Copy, {p.root / "x.txt", p.root / "y.txt"}, Clash::Replace);
  CHECK(copied.changes.size() == 3);  // the old one went to the trash
  const auto back = p.go(Work::Kind::Undo, copied.changes);
  CHECK(back.failed.empty() && content(p.root / "to/x.txt") == "old" && !fs::exists(p.root / "to/y.txt"));
  const auto again = p.go(Work::Kind::Redo, back.changes);
  CHECK(again.failed.empty() && content(p.root / "to/x.txt") == "new" && content(p.root / "to/y.txt") == "y");
  CHECK(p.go(Work::Kind::Undo, again.changes).failed.empty() && content(p.root / "to/x.txt") == "old");

  const auto moved = p.run(Work::Kind::Move, {p.root / "y.txt"});
  write(p.root / "y.txt", "another");
  const auto blocked = p.go(Work::Kind::Undo, moved.changes);  // never over something else
  CHECK(blocked.failed.size() == 1 && blocked.failed[0].second == EEXIST && blocked.changes.empty());
  CHECK(content(p.root / "y.txt") == "another" && content(p.root / "to/y.txt") == "y");
  fs::remove(p.root / "y.txt");
  fs::remove(p.root / "to/y.txt");
  CHECK(p.go(Work::Kind::Undo, moved.changes).failed.at(0).second == ENOENT);
}

void test_careful_copies() {
  Place p;
  const std::string big(2 * 1024 * 1024 + 3, 'x');
  write(p.root / "a/one", big);
  write(p.root / "a/empty", "");
  nexo::Progress progress;
  const auto out = nexo::do_work({Work::Kind::Copy, {p.root / "a"}, p.root / "to", Clash::Skip, p.root / "data", true, true, {}}, progress);
  CHECK(out.failed.empty() && content(p.root / "to/a/one") == big && content(p.root / "to/a/empty").empty());
  CHECK(std::distance(fs::directory_iterator(p.root / "to/a"), fs::directory_iterator()) == 2);  // no parts are left
}

void test_strange_notes() {
  Place p;
  write(p.root / ".Trash-1/files/x", "1");
  write(p.root / ".Trash-1/info/x.trashinfo", "[Trash Info]\nPath=../../etc/x\n");
  CHECK(nde::original_place(p.root / ".Trash-1/files/x").empty());  // not out of its disk
  write(p.root / ".Trash-1/info/x.trashinfo", "[Trash Info]\nPath=sub/x%201\n");
  CHECK(nde::original_place(p.root / ".Trash-1/files/x") == p.root / "sub/x 1");
  write(p.root / "files/x", "1");
  write(p.root / "info/x.trashinfo", "mine");
  p.run(Work::Kind::Delete, {p.root / "files/x"});
  CHECK(content(p.root / "info/x.trashinfo") == "mine");  // that was no trash
}

void test_find_below() {
  Place p;
  const nde::MimeTypes types;
  for (const char *name : {"abc", "s/abc.txt", "s/t/xabc", "s/other", ".h/abc", "s/.abc"}) write(p.root / "f" / name, "1");
  fs::create_directory_symlink(p.root / "f", p.root / "f/s/loop");
  const auto simple = [](const std::string &name) { return name; };
  std::atomic<bool> stop = false;
  auto found = nexo::find_below(p.root / "f", "abc", false, simple, types, stop);
  CHECK(found.size() == 2 && std::ranges::all_of(found, [](const auto &i) { return i.note.starts_with("s"); }));
  CHECK(nexo::find_below(p.root / "f", "abc", true, simple, types, stop).size() == 4);
  stop = true;
  CHECK(nexo::find_below(p.root / "f", "abc", true, simple, types, stop).empty());
}

void test_options() {
  Place p;
  nexo::Options options;
  CHECK(nexo::read_options(p.root / "none") == options);
  options.look = {nexo::Layout::Beside, nexo::Sort::Time, true, 5};
  options.dates = nexo::Dates::Own;
  options.own_date = "%d = %m";
  options.scripts = nexo::Scripts::Ask;
  options.single_click = options.verify = true;
  options.side_icon = 24;
  nde::give_keys(options.shortcuts, static_cast<std::size_t>(nexo::Action::Undo), {{.key = 0xffc6}});
  nde::give_keys(options.shortcuts, static_cast<std::size_t>(nexo::Action::Split), {});
  write(p.root / "o", nexo::options_text(options));
  CHECK(nexo::read_options(p.root / "o") == options);
  write(p.root / "o", "zoom=99\nside-icon=-5\npicture-size=x\nlayout=round\nlist=yes\nkey-undo=Hyper+Q\n");
  const nexo::Options wrong = nexo::read_options(p.root / "o");
  CHECK(wrong.look.zoom == 5 && wrong.side_icon == nexo::Options::kLeastSideIcon && wrong.picture_size == 40);
  CHECK(wrong.look.layout == nexo::Layout::List);  // as the first version wrote it
  std::vector<nde::Shortcut> seen;
  for (const nexo::ActionInfo &info : nexo::actions()) {
    const auto keys = nde::parse_shortcuts(info.keys);
    CHECK(nde::text_of(keys) == info.keys);  // so nothing in the table is misspelt
    for (const nde::Shortcut &key : keys) {
      CHECK(nde::fits(key, true) && std::ranges::find(seen, key) == seen.end());
      seen.push_back(key);
    }
  }
  CHECK(nexo::actions().size() == nexo::kActions);
  const nexo::Looks looks{{"/a b=c/ż", options.look}, {"/x", {}}};
  write(p.root / "l", nexo::looks_text(looks));
  CHECK(nexo::read_looks(p.root / "l") == looks);
}

// A computer with Windows as far as it matters, on this one: answers one
// question on UDP and one on its web server.
class PretendedWindows {
 public:
  PretendedWindows() : udp_(open_at(SOCK_DGRAM, port)), web_(open_at(SOCK_STREAM, web_port_)) {
    if (listen(web_, 1) != 0) std::abort();
    thread_ = std::thread([this] { serve(); });
  }
  ~PretendedWindows() {
    thread_.join();
    close(udp_);
    close(web_);
  }
  std::uint16_t port = 0;
  std::string asked;  // of the web server

 private:
  static int open_at(int type, std::uint16_t &port) {
    const int fd = socket(AF_INET, type, 0);
    timeval patience{3, 0};
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof(patience)) != 0 ||
        bind(fd, reinterpret_cast<sockaddr *>(&address), size) != 0 ||
        getsockname(fd, reinterpret_cast<sockaddr *>(&address), &size) != 0)
      std::abort();
    port = ntohs(address.sin_port);
    return fd;
  }
  void serve() {
    std::array<char, 8192> room{};
    sockaddr_in from{};
    socklen_t size = sizeof(from);
    if (recvfrom(udp_, room.data(), room.size(), 0, reinterpret_cast<sockaddr *>(&from), &size) <= 0) return;
    const std::string answer = "<s:Envelope><s:Body><d:ProbeMatches><d:ProbeMatch><a:EndpointReference><a:Address>urn:uuid:1-2"
        "</a:Address></a:EndpointReference><d:XAddrs>http://10.0.0.1:80/no http://127.0.0.1:" + std::to_string(web_port_) +
        "/1-2/</d:XAddrs></d:ProbeMatch></d:ProbeMatches></s:Body></s:Envelope>";
    for (const std::string &text : {std::string("nonsense <"), answer, answer})
      if (sendto(udp_, text.data(), text.size(), 0, reinterpret_cast<sockaddr *>(&from), size) < 0) return;
    const int client = accept(web_, nullptr, nullptr);
    if (client < 0) return;
    while (asked.find("</soap:Envelope>") == std::string::npos) {
      const ssize_t got = recv(client, room.data(), room.size(), 0);
      if (got <= 0) break;
      asked.append(room.data(), static_cast<std::size_t>(got));
    }
    const std::string facts = "HTTP/1.1 200 OK\r\n\r\n<x><pub:Computer xmlns:pub=\"y\">BIURO-PC/Workgroup:DOM</pub:Computer></x>";
    static_cast<void>(send(client, facts.data(), facts.size(), MSG_NOSIGNAL));
    close(client);
  }

  std::uint16_t web_port_ = 0;
  int udp_, web_;
  std::thread thread_;
};

void test_windows_computers() {
  const std::atomic<bool> stop = false;
  {
    PretendedWindows windows;
    const auto found = nexo::find_computers(stop, {"127.0.0.1", windows.port, std::chrono::milliseconds(400)});
    CHECK(found == std::vector<nexo::Computer>{{"127.0.0.1", "BIURO-PC"}});
    CHECK(windows.asked.starts_with("POST /1-2/ HTTP/1.0\r\n") && windows.asked.find("urn:uuid:1-2<") != std::string::npos);
  }
  const auto match = [](const std::string &id, const std::string &addresses) {
    return nexo::read_match("<ProbeMatch><Address>" + id + "</Address><XAddrs>" + addresses + "</XAddrs></ProbeMatch>", "1.2.3.4");
  };
  CHECK(match("a", " http://1.2.3.4:5357/x ").port == 5357 && match("a", "http://1.2.3.4:5357").path == "/");
  for (const char *wrong : {"", "http://1.2.3.5:80/", "http://1.2.3.4:0/", "http://1.2.3.4:99999/", "http://1.2.3.4:80x/", "http://1.2.3.4:/",
                            "http://1.2.3.4:80/\xc5"})
    CHECK(match("a", wrong).id.empty());
  CHECK(match("a&b", "http://1.2.3.4:80/").id.empty() && match("", "http://1.2.3.4:80/").id.empty());
  for (const char *wrong : {"", "<", "<Computer>", "<Computer/>", "<Computer></Computer>", "<Computer>/x</Computer>", "<Computer>a b</Computer>"})
    CHECK(nexo::read_computer_name(wrong).empty());
  CHECK(nexo::read_computer_name("<p:Computer>PC\\Domain:X</p:Computer>") == "PC");
}

void test_delete_keeps_what_links_lead_to() {
  Place p;
  write(p.root / "mine/file", "1");
  fs::create_directories(p.root / "a");
  fs::create_directory_symlink(p.root / "mine", p.root / "a/link");
  CHECK(p.run(Work::Kind::Delete, {p.root / "a"}).failed.empty());
  CHECK(!fs::exists(p.root / "a") && content(p.root / "mine/file") == "1");
}

void test_listing() {
  Place p;
  const nde::MimeTypes types;
  for (const char *name : {"file10", "file2", "File1", ".hidden", "old~", "a01", "a1"}) write(p.root / "l" / name, "12");
  fs::create_directories(p.root / "l/zfolder");
  fs::create_symlink("nowhere", p.root / "l/broken");
  auto listing = nexo::list_folder(p.root / "l", types);
  CHECK(listing.error == 0 && listing.items.size() == 9);
  nexo::sort_items(listing.items, nexo::Sort::Name, false);
  const auto at = [&](const char *name) { return std::ranges::find(listing.items, name, &nexo::Item::name) - listing.items.begin(); };
  CHECK(at("zfolder") == 0 && at("file2") < at("file10"));
  CHECK(listing.items[static_cast<std::size_t>(at(".hidden"))].hidden && listing.items[static_cast<std::size_t>(at("broken"))].link);
  nexo::sort_items(listing.items, nexo::Sort::Name, true);
  CHECK(at("zfolder") == 0 && at("file2") > at("file10"));
  CHECK(nexo::list_folder(p.root / "missing", types).error == ENOENT);
  CHECK(nexo::compare_names("1", "01") != 0 && nexo::compare_names("x9", "x10") < 0 && nexo::compare_names("a", "a") == 0);
  CHECK(nexo::compare_names("99999999999999999999998", "99999999999999999999999") < 0);
}

void test_addresses() {
  const auto files = nde::files_from_addresses("file:///a%20b/%C5%BC\r\n# no\nfile://localhost/c\nfile://other/d\nhttp://x/\nfile:///e%2\nfile:///f%00g\nfile:///h%zz");
  CHECK(files == std::vector<fs::path>{"/a b/ż", "/c", "/e%2", "/h%zz"});
  CHECK(nde::file_address("/a b/ż") == "file:///a%20b/%C5%BC");
  CHECK(nde::unescape_path("%41%") == "A%" && nde::unescape_path("%4") == "%4" && nde::unescape_path("") == "");
}

void test_user_folders() {
  Place p;
  fs::create_directories(p.root / "Muzyka");
  write(p.root / "dirs", "# x\nXDG_MUSIC_DIR=\"$HOME/Muzyka/\"\nXDG_VIDEOS_DIR=\"$HOME/none\"\nXDG_DESKTOP_DIR=\"$HOME/\"\nXDG_X_DIR=\"/\"\nXDG_PICTURES_DIR=\"\n");
  const auto found = nexo::user_folders(p.root / "dirs", p.root);
  CHECK(found.size() == 1 && found[0].kind == "MUSIC" && found[0].path == p.root / "Muzyka");
}

void test_network_addresses() {
  using namespace nexo;
  CHECK(clean_address("SMB://Nas/Music") == "smb://nas/Music");
  CHECK(clean_address("sftp://jan:secret@host:2222/a") == "sftp://jan@host:2222/a");  // never a password
  CHECK(clean_address("ftp://host") == "ftp://host/");
  for (const char *wrong : {"", "nas", "file:///x", "http://x/", "smb://", "smb:///x", "smb://a b/", "sftp://-oProxy/", "smb://x/\n"})
    CHECK(clean_address(wrong).empty());
  CHECK(make_address("smb", "nas", "/My Music", "") == "smb://nas/My%20Music");
  CHECK(make_address("sftp", "host", "", "a@b") == "sftp://a%40b@host/");
  CHECK(make_address("smb", "nas/x", "", "").empty() && make_address("smb", "", "x", "").empty());
  CHECK(is_server("smb://nas/") && is_server("network:///") && !is_server("smb://nas/x") && !is_server("ftp://h/"));
  CHECK(name_of_address("smb://nas/My%20Music/") == "My Music (nas)" && name_of_address("ftp://h/") == "h");
  CHECK(is_mount_of("smb-share:server=nas,share=my%20music", "smb://nas/My%20Music/sub"));
  CHECK(!is_mount_of("smb-share:server=nas,share=other", "smb://nas/music"));
  CHECK(is_mount_of("sftp:host=h,user=jan", "sftp://jan@h:22/") && !is_mount_of("sftp:host=h", "sftp://jan@h/"));
  CHECK(is_mount_of("dav:host=h,ssl=true", "davs://h/x") && !is_mount_of("ftp:host=h", "sftp://h/"));
  CHECK(name_of_mount("smb-share:server=nas,share=music") == "music (nas)" && name_of_mount("strange") == "strange");
  const auto found = read_listing("network:///a\t0\t(shortcut)\tstandard::display-name=My NAS standard::target-uri=smb://nas/\n"
                                  "junk\n\nsmb://nas/x\t0\t(mountable)\tstandard::display-name=X\n");
  CHECK(found == std::vector<NetworkDrive>{{"smb://nas/", "My NAS"}, {"smb://nas/x", "X"}});
  Place p;
  write(p.root / "drives", network_drives_text({{"smb://nas/x", "a\nftp://evil/ b"}, {"ftp://h/", "My server"}}) + "nonsense\n");
  CHECK(read_network_drives(p.root / "drives") == std::vector<NetworkDrive>{{"smb://nas/x", "a ftp://evil/ b"}, {"ftp://h/", "My server"}});
}

void test_details() {
  Place p;
  const std::atomic<bool> go{false}, stop{true};
  write(p.root / "d/one.JPG", std::string(5000, 'x'));
  write(p.root / "d/.two.jpg", "1234567");
  write(p.root / "d/in/three.txt", "a\nb\nc");
  fs::create_hard_link(p.root / "d/one.JPG", p.root / "d/in/again");
  fs::create_symlink("nowhere", p.root / "d/link");
  const nexo::TreeDetails tree = nexo::look_through({p.root / "d"}, go);
  CHECK(tree.files == 5 && tree.folders == 1 && tree.hidden == 1 && tree.links == 1 && tree.unread == 0);
  CHECK(tree.bytes == 2 * 5000 + 7 + 5 && tree.largest.bytes == 5000);
  const auto common = nexo::most_common(tree, 1);
  CHECK(common.size() == 1 && common[0].first == "jpg" && common[0].second == 2);
  const nexo::TreeDetails one = nexo::look_through({p.root / "d/one.JPG"}, go);
  CHECK(one.files == 1 && one.folders == 0 && one.bytes == 5000 && one.on_disk <= tree.on_disk);

  const nexo::FileDetails text = nexo::look_at(p.root / "d/in/three.txt", "text/plain", go);
  CHECK(text.lines == 3 && !text.picture && text.machine.empty() && text.room >= text.free && text.room > 0);
  CHECK(!nexo::look_at(p.root / "missing", "text/plain", go).lines);

  // The examples of the standard, and lengths around the end of a block.
  write(p.root / "abc", "abc");
  write(p.root / "empty", "");
  write(p.root / "two", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
  CHECK(nexo::sha256_of(p.root / "abc", go) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(nexo::sha256_of(p.root / "empty", go) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(nexo::sha256_of(p.root / "two", go) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  write(p.root / "million", std::string(1000000, 'a'));
  CHECK(nexo::sha256_of(p.root / "million", go) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(nexo::sha256_of(p.root / "abc", stop).empty() && nexo::sha256_of(p.root / "missing", go).empty());
}

void test_programs_and_disks() {
  std::string head("\x7f" "ELF\x02\x01", 6);
  head.resize(64);
  head[18] = 62;
  CHECK(nexo::machine_of(head) == "x86-64");
  head[5] = 2;  // the other order of bytes
  head[18] = 0;
  head[19] = 21;
  CHECK(nexo::machine_of(head) == "PowerPC 64");
  CHECK(nexo::machine_of("\x7f" "ELF").empty() && nexo::machine_of(std::string(64, 'x')).empty());

  const std::vector<nde::Mount> mounts{{"a", "/", "ext4", {}}, {"b", "/home", "btrfs", {}}, {"c", "/home/us", "xfs", {}}};
  const auto disk = [&](const char *path) { return nexo::mount_of(path, mounts).value_or(nde::Mount()).source; };
  CHECK(disk("/etc/x") == "a" && disk("/home/user/x") == "b" && disk("/home/us/x") == "c" && disk("/home") == "b");
}

void test_media() {
  const auto film = nexo::parse_media(
      "codec_name=png\ncodec_type=video\nwidth=500\nheight=500\navg_frame_rate=0/0\nDISPOSITION:attached_pic=1\n"
      "codec_name=h264\ncodec_type=video\nwidth=1920\nheight=1080\navg_frame_rate=30000/1001\nDISPOSITION:attached_pic=0\n"
      "codec_name=aac\ncodec_type=audio\nsample_rate=48000\nchannels=2\navg_frame_rate=0/0\n"
      "duration=3723.4\nbit_rate=800000\nTAG:title=A = B\n");
  CHECK(film && film->video == "h264" && film->width == 1920 && film->frames > 29.9 && film->frames < 30);
  CHECK(film && film->audio == "aac" && film->rate == 48000 && film->channels == 2 && film->bits == 800000 && film->title == "A = B");
  CHECK(film && nexo::length_text(film->seconds) == "1:02:03" && nexo::length_text(61) == "1:01" && nexo::length_text(0).empty());
  CHECK(!nexo::parse_media("") && !nexo::parse_media("duration=N/A\nbit_rate=-5\nno line"));
  CHECK(nexo::media_command("/x/a b").back() == "file:/x/a b");
}

}  // namespace

int main() {
  test_details();
  test_programs_and_disks();
  test_media();
  test_copy();
  test_clashes();
  test_into_itself();
  test_failures();
  test_other_disk();
  test_stop();
  test_trash();
  test_undo();
  test_careful_copies();
  test_strange_notes();
  test_find_below();
  test_options();
  test_windows_computers();
  test_delete_keeps_what_links_lead_to();
  test_listing();
  test_addresses();
  test_user_folders();
  test_network_addresses();
  std::puts(failures ? "some tests failed" : "all tests of the core passed");
  return failures ? 1 : 0;
}
