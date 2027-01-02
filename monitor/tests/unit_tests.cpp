// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <unistd.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "usage.hpp"

using namespace nexo;
namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

void put(const fs::path &file, const std::string &text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

std::string stat_line(int pid, const std::string &name, int parent, int ticks, unsigned flags = 0) {
  return std::to_string(pid) + " (" + name + ") S " + std::to_string(parent) + " 1 1 0 -1 " + std::to_string(flags) + " 0 0 0 0 " +
         std::to_string(ticks) + " 5 0 0 20 -3 7 0 4242 1000 200 0\n";
}

void test_stat() {
  const auto stat = parse_stat(stat_line(7, "a b) (c", 3, 10));
  CHECK(stat && stat->name == "a b) (c" && stat->state == 'S' && stat->parent == 3 && stat->ticks == 15);
  CHECK(stat && stat->nice == -3 && stat->threads == 7 && stat->started == 4242);
  for (const char *bad : {"", "7", "7 (x", "7 )x( S 1", "7 (x) S 1 2 3", "()"}) CHECK(!parse_stat(bad));
}

void test_ps() {
  CHECK(near(parse_ps_time("02:03"), 123) && near(parse_ps_time("1-00:00:01"), 86401) && near(parse_ps_time("0:01.50"), 1.5));
  CHECK(near(parse_ps_time(""), 0) && near(parse_ps_time("x"), 0));
  const auto all = parse_ps("  12   1  1000   5  2048  0:02 Ss /usr/bin/thing --with  two\n broken\n-1 0 0 0 0 0 S x\n");
  CHECK(all.size() == 1);
  CHECK(!all.empty() && all[0].name == "thing" && all[0].command == "/usr/bin/thing --with  two" && all[0].memory == 2048 * 1024 &&
        all[0].nice == 5 && all[0].state == 'S');
}

// A small computer: two processors, a drive, a network and a card.
void test_reading() {
  std::string pattern = (fs::temp_directory_path() / "nexo-monitor-XXXXXX").string();
  CHECK(mkdtemp(pattern.data()) != nullptr);
  const fs::path root = pattern, proc = root / "proc", sys = root / "sys";
  put(proc / "stat", "cpu 100 0 100 700 100 0 0 0 50 0\ncpu0 100 0 100 300 0 0 0 0\ncpu1 0 0 0 400 100 0 0 0\nintr 1\n");
  put(proc / "meminfo", "MemTotal: 1000 kB\nMemAvailable:  400 kB\nCached: 100 kB\nSwapTotal: 50 kB\nSwapFree: 40 kB\n");
  put(proc / "uptime", "12.5 3\n");
  put(proc / "diskstats", "8 0 sda 1 0 8 0 1 0 16 0 0 1500 0\n8 1 sda1 1 0 8 0 1 0 16 0 0 1500 0\n7 0 loop0 1 0 8 0 1 0 16 0 0 1500 0\n");
  put(sys / "block/sda/size", "1000\n");
  put(sys / "block/sda/device/model", "Fast one   \n");
  put(sys / "block/loop0/size", "1000\n");
  put(sys / "class/net/eth0/device/x", "");
  put(sys / "class/net/eth0/statistics/rx_bytes", "1000\n");
  put(sys / "class/net/eth0/statistics/tx_bytes", "10\n");
  put(sys / "class/net/lo/statistics/rx_bytes", "1000\n");
  put(sys / "class/drm/card0/device/gpu_busy_percent", "25\n");
  put(sys / "class/drm/card0/device/vendor", "0x1002\n");
  put(sys / "class/drm/card0-DP-1/status", "connected\n");
  put(sys / "class/drm/card1/device/gpu_busy_percent", "50\n");
  put(sys / "class/drm/card1/device/power/runtime_status", "suspended\n");
  put(sys / "class/hwmon/hwmon0/name", "k10temp\n");
  put(sys / "class/hwmon/hwmon0/temp1_input", "41500\n");
  put(sys / "devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "2000000\n");
  put(sys / "devices/system/cpu/cpu1/cpufreq/scaling_cur_freq", "4000000\n");
  put(proc / "10/stat", stat_line(10, "very-long-name-", 1, 0));
  put(proc / "10/statm", "100 30 10 0 0 0 0\n");
  put(proc / "10/cmdline", std::string("/opt/very-long-name-of-it\0--flag\0", 33));
  put(proc / "10/io", "rchar: 5\nread_bytes: 100\nwrite_bytes: 50\n");
  put(proc / "10/fdinfo/3", "drm-pdev:\t0000:0a:00.0\ndrm-client-id:\t7\ndrm-engine-gfx:\t1000000000 ns\ndrm-engine-capacity-gfx:\t2\n");
  put(proc / "10/fdinfo/4", "drm-pdev:\t0000:0a:00.0\ndrm-client-id:\t7\ndrm-engine-gfx:\t1000000000 ns\n");
  fs::create_directories(proc / "10/fd");
  for (const char *fd : {"3", "4"}) fs::create_symlink("/dev/dri/renderD128", proc / "10/fd" / fd);
  put(proc / "2/stat", stat_line(2, "kthreadd", 0, 0, 0x00200000));
  put(proc / "11/stat", "broken");

  Sampler sampler(proc, sys);
  Snapshot first = sampler.take();
  CHECK(first.processes.size() == 1);
  if (!first.processes.empty()) {
    const Process &p = first.processes[0];
    CHECK(p.name == "very-long-name-of-it" && p.command == "/opt/very-long-name-of-it --flag" && p.disk == 150 && p.user == getuid());
    CHECK(p.memory == 20 * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE)) && near(p.graphics_seconds, 1));
  }
  CHECK(first.memory == 1000 * 1024 && first.available == 400 * 1024 && first.swap_free == 40 * 1024 && near(first.up, 12.5));
  CHECK(first.drives.size() == 1 && first.drives[0].name == "Fast one" && first.drives[0].size == 512000 && near(first.drives[0].busy, 1.5));
  CHECK(first.links.size() == 1 && first.links[0].id == "eth0");
  CHECK(first.cards.size() == 1 && near(first.cards[0].busy, 0.25));
  CHECK(first.degrees && near(*first.degrees, 41.5) && near(first.megahertz, 3000));

  put(proc / "stat", "cpu 150 0 100 750 100 0 0 0 99 0\ncpu0 150 0 100 300 0 0 0 0\ncpu1 0 0 0 450 100 0 0 0\n");
  put(proc / "diskstats", "8 0 sda 1 0 8 0 1 0 20 0 0 2500 0\n");
  Snapshot second = sampler.take();
  second.when = first.when + std::chrono::seconds(2);
  second.processes[0].seconds += 1;
  second.processes[0].graphics_seconds += 0.5;
  const Now now = compare(&first, second);
  CHECK(near(now.processor, 0.5) && now.processors.size() == 2 && near(now.processors[0], 1) && near(now.processors[1], 0));
  CHECK(near(now.processes[0].usage.processor, 0.25) && near(now.processes[0].usage.graphics, 0.25));
  CHECK(near(now.drives[0].written, 1024) && near(now.drives[0].busy, 0.5) && near(now.disk, 0.5) && near(now.graphics, 0.25));
  // Sums that went back, and another process with the same number.
  second.processes[0].started = 1;
  const Now back = compare(&second, first);
  CHECK(near(back.drives[0].written, 0) && near(back.processes[0].usage.processor, 0) && near(back.processor, 0));
  CHECK(near(compare(nullptr, first).processor, 0));
  fs::remove_all(root);
}

void test_groups() {
  const auto running = [](pid_t pid, pid_t parent, const char *name, uid_t user = 1000) {
    Running r;
    r.process.pid = pid;
    r.process.parent = parent;
    r.process.name = name;
    r.process.user = user;
    r.usage.memory = 1;
    return r;
  };
  std::vector<Running> all{running(1, 0, "init", 0),      running(10, 1, "browser"),  running(12, 11, "tab"), running(11, 10, "zygote"),
                           running(20, 1, "terminal"),    running(21, 20, "shell"),   running(22, 21, "editor"), running(30, 1, "helper"),
                           running(31, 30, "helper"),     running(32, 31, "other"),   running(40, 41, "loop"),  running(41, 40, "loop")};
  const auto groups = group(all, {{10, {"Browser", "web", true}}, {20, {"Terminal", "", false}}, {22, {"", "", false}}}, 1000);
  const auto find = [&groups](const std::string &name) {
    for (const Group &g : groups)
      if (g.name == name) return g;
    return Group{};
  };
  CHECK(find("Browser").members.size() == 3 && find("Browser").members[0]->process.pid == 10 && find("Browser").hangs);
  CHECK(find("Browser").usage.memory == 3 && find("Browser").kind == Kind::App);
  CHECK(find("Terminal").members.size() == 2 && find("editor").members.size() == 1 && find("editor").kind == Kind::App);
  CHECK(find("helper").members.size() == 2 && find("other").members.size() == 1 && find("other").kind == Kind::Background);
  CHECK(find("init").kind == Kind::System);
  std::size_t members = 0;
  for (const Group &g : groups) members += g.members.size();
  CHECK(members == all.size());  // also those whose parents go round
}

// Names as NixOS and the kernel leave them.
void test_names() {
  std::string pattern = (fs::temp_directory_path() / "nexo-monitor-XXXXXX").string();
  CHECK(mkdtemp(pattern.data()) != nullptr);
  const fs::path root = pattern;
  const std::vector<std::array<std::string, 3>> all{{".firefox-wrappe", "/bin/firefox", "firefox"},
                                                    {".vi-wrapped", "/nix/.vi-wrapped", "vi"},
                                                    {"python3", "/bin/something", "python3"},
                                                    {"Web Content", "/lib/firefox", "Web Content"},
                                                    {".hidden", "", ".hidden"}};
  for (std::size_t i = 0; i < all.size(); ++i) {
    const std::string folder = std::to_string(100 + i);
    put(root / folder / "stat", stat_line(static_cast<int>(100 + i), all[i][0], 1, 0));
    put(root / folder / "cmdline", all[i][1]);
  }
  const Snapshot now = Sampler(root, root / "none").take();
  CHECK(now.processes.size() == all.size());
  for (std::size_t i = 0; i < std::min(all.size(), now.processes.size()); ++i) CHECK(now.processes[i].name == all[i][2]);
  fs::remove_all(root);
}

void test_here() {
  Sampler sampler("/proc", "/nowhere");  // the drivers of graphics cards are not ours to test
  const Snapshot now = sampler.take();
  bool found = false;
  for (const Process &p : now.processes)
    if (p.pid == getpid()) found = is_there(p.pid, p.started) && (p.started == 0 || !is_there(p.pid, p.started + 1));
  CHECK(found && now.memory > 0);
  CHECK(!is_there(0, 0) && !is_there(-1, 0) && !is_there(1, 0));
}

}  // namespace

int main() {
  test_stat();
  test_ps();
  test_reading();
  test_groups();
  test_names();
  test_here();
  CHECK(duration_text(3661) == "1:01:01" && duration_text(90061) == "1:01:01:01" && duration_text(-5) == "0:00:00");
  return failures == 0 ? 0 : 1;
}
