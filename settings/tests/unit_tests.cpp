// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <unistd.h>
#if __has_include(<crypt.h>)
#include <crypt.h>
#endif

#include <cstdio>
#include <string>

#include "answers.hpp"
#include "passwords.hpp"

using namespace nexo;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line) {
  if (ok) return;
  std::printf("line %d: %s\n", line, what);
  ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

void test_clock() {
  const ClockAnswer clock = read_clock("Timezone=Europe/Warsaw\nLocalRTC=no\nCanNTP=yes\nNTP=yes\nNTPSynchronized=no\nTimeUSec=Mon\n");
  CHECK(clock.zone == "Europe/Warsaw" && clock.can_network && clock.by_network && !clock.exact);
  CHECK(read_clock("").zone.empty() && read_clock("\n==\nNTP").zone.empty());
  CHECK(read_time("2026-12-28 9:05") == "2026-12-28 09:05:00" && read_time(" 2028-02-29 23:59 ") == "2028-02-29 23:59:00");
  for (const char *wrong : {"", "2026-02-29 10:00", "2026-13-01 10:00", "2026-00-01 10:00", "2026-01-00 10:00", "2026-01-01 24:00", "2026-01-01 10:60",
                            "2026-01-01", "2026-01-01 10:00 --help", "-026-01-01 10:00", "1969-01-01 10:00", "2026-01-01 -1:00"})
    CHECK(!read_time(wrong));
}

void test_printers() {
  const PrinterAnswer all = read_printers(
      "printer Laser-2 is idle.  enabled since Mon 28 Dec 2026\n\tReady to print.\n"
      "printer Old disabled since Mon 28 Dec 2026 -\n\treason unknown\n"
      "printer Ink now printing Ink-7.  enabled since Mon\n"
      "system default destination: Laser-2\n"
      "Laser-2-12              me              1024   Mon 28 Dec 2026\nInk-7 you 5 Mon\n");
  CHECK(all.printers.size() == 3 && all.printers[0].name == "Laser-2" && all.printers[0].state == Printer::State::Ready);
  CHECK(all.printers.size() == 3 && all.printers[1].state == Printer::State::Stopped && all.printers[2].state == Printer::State::Printing);
  CHECK(all.usual == "Laser-2" && all.jobs.size() == 2 && all.jobs[0].first == "Laser-2-12" && all.jobs[0].second == "me");
  const PrinterAnswer none = read_printers("no system default destination\nlpstat: No destinations added.\nprinter\nprinter \n-1 a\nx- a\n");
  CHECK(none.printers.empty() && none.usual.empty() && none.jobs.empty());
}

void test_profiles() {
  const ProfileAnswer all = read_profiles(
      "  performance:\n    CpuDriver:\tamd_pstate\n    Degraded:   no\n\n* balanced:\n    CpuDriver:\tamd_pstate\n\n  power-saver:\n");
  CHECK((all.names == std::vector<std::string>{"power-saver", "balanced", "performance"}) && all.now == "balanced");
  CHECK(read_profiles("").names.empty() && read_profiles("  :\n*\n").names.empty());
}

void test_keys() {
  const KeyLines keys = read_keys("Super+Shift+S = exec:sh -c \"a=b\"\nbad\n= x\nAlt+F4 = close\n");
  CHECK(keys.size() == 2 && keys[0].first == "Super+Shift+S" && keys[0].second == "exec:sh -c \"a=b\"" && keys[1].second == "close");
  const KeyLines own = keys_section("[general]\nfocus = click\n[keys]\n# Super+A = no\nSuper+B = close\n[x]\nc = d\n");
  CHECK(own.size() == 1 && own[0].first == "Super+B");
}

void test_login_names() {
  for (const char *good : {"anna", "_x", "a1-b_c", "abcdefghijklmnopqrstuvwxyz01234"}) CHECK(good_login_name(good));
  for (const char *bad : {"", "Anna", "1a", "-a", "a b", "a:b", "\xc5\x82ukasz", "a/b", "a\n", "abcdefghijklmnopqrstuvwxyz012345"}) CHECK(!good_login_name(bad));
  CHECK(suggested_login_name("zofia nowak") == "zofia" && suggested_login_name(" 7 a.b!c d") == "abc");
  CHECK(suggested_login_name("").empty() && suggested_login_name("7 \xe6\x98\x8e").empty());
  CHECK(good_login_name(suggested_login_name(std::string(100, 'a'))));
}

void test_hashes() {
  const std::string one = hash_of("secret"), two = hash_of("secret");
  CHECK(one.starts_with("$") && one != two);  // each has salt of its own
  CHECK(std::string(crypt("secret", one.c_str())) == one && std::string(crypt("Secret", one.c_str())) != one);
}

void test_complaints() {
  CHECK(complaint_of("Current password: New password: Retype new password: You must choose a longer password.\npasswd: Authentication token manipulation error\n") ==
        "You must choose a longer password.\nAuthentication token manipulation error");
  CHECK(complaint_of("").empty() && complaint_of("New password: \n\n").empty() && complaint_of("New password:").empty());
}

}  // namespace

int main() {
  test_login_names();
  test_hashes();
  test_complaints();
  test_clock();
  test_printers();
  test_profiles();
  test_keys();
  if (failures == 0) std::puts("all unit tests passed");
  return failures == 0 ? 0 : 1;
}
