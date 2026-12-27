// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The work with files, in a folder of its own that goes away at the end.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "addresses.hpp"
#include "file_work.hpp"
#include "listing.hpp"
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
  CHECK(p.run(Work::Kind::Trash, {fs::path(other) / "a"}).failed.at(0).second == EXDEV);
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
  CHECK(nexo::list_trash(p.root / "data", types).items.empty());
  write(p.root / "ż %41.txt", "1");
  write(p.root / "gone.txt", "2");
  p.run(Work::Kind::Trash, {p.root / "ż %41.txt", p.root / "gone.txt"});
  auto listing = nexo::list_trash(p.root / "data", types);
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

}  // namespace

int main() {
  test_copy();
  test_clashes();
  test_into_itself();
  test_failures();
  test_other_disk();
  test_stop();
  test_trash();
  test_delete_keeps_what_links_lead_to();
  test_listing();
  test_addresses();
  test_user_folders();
  test_network_addresses();
  std::puts(failures ? "some tests failed" : "all tests of the core passed");
  return failures ? 1 : 0;
}
