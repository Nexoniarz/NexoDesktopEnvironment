// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "sampler.hpp"

#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <set>

#include "nvidia.hpp"

extern char **environ;

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t kKibi = 1024;
constexpr double kNano = 1e9, kMilli = 1000;

struct Fd {
  explicit Fd(int number) : fd(number) {}
  ~Fd() {
    if (fd >= 0) close(fd);
  }
  Fd(const Fd &) = delete;
  Fd &operator=(const Fd &) = delete;
  int fd;
};

// Hundreds of small files a second: without streams, which cost more than the reading.
std::string read_all(int fd, std::size_t most) {
  std::string text;
  std::array<char, 4096> part{};
  while (text.size() < most) {
    const ssize_t got = read(fd, part.data(), part.size());
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) break;
    text.append(part.data(), static_cast<std::size_t>(got));
  }
  return text;
}
std::string read_file(const fs::path &file, std::size_t most = std::size_t{1} << 20) {
  const Fd in(open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
  return in.fd < 0 ? std::string() : read_all(in.fd, most);
}

template <typename Number>
Number number(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  Number value{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc() ? value : Number{};
}
std::uint64_t whole(std::string_view text) { return number<std::uint64_t>(text); }
std::uint64_t whole_in(const fs::path &file) { return whole(read_file(file)); }

std::string_view next_line(std::string_view &text) {
  const std::size_t end = std::min(text.find('\n'), text.size());
  const std::string_view line = text.substr(0, end);
  text.remove_prefix(std::min(end + 1, text.size()));
  return line;
}
std::vector<std::string_view> words(std::string_view line) {
  std::vector<std::string_view> out;
  constexpr std::string_view kSpace = " \t\n";
  for (std::size_t at = line.find_first_not_of(kSpace); at != std::string_view::npos;) {
    const std::size_t end = std::min(line.find_first_of(kSpace, at), line.size());
    out.push_back(line.substr(at, end - at));
    at = line.find_first_not_of(kSpace, end);
  }
  return out;
}
// The value in the line "name: value".
std::string_view field(std::string_view text, std::string_view name) {
  while (!text.empty()) {
    const std::string_view line = next_line(text);
    if (line.size() > name.size() && line.starts_with(name) && line[name.size()] == ':') return line.substr(name.size() + 1);
  }
  return {};
}

std::string first_line(const fs::path &file) {
  const std::string text = read_file(file);
  std::string_view rest = text;
  std::string line(next_line(rest));
  while (!line.empty() && line.back() == ' ') line.pop_back();
  return line;
}

std::vector<std::string> names_in(const fs::path &folder) {
  std::vector<std::string> out;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    out.push_back(it->path().filename().string());
  std::ranges::sort(out);
  return out;
}

// The kernel cuts the name after 15 letters; the command has all of it.
void name_from_command(Process &p, const std::string &arguments) {
  constexpr std::size_t kCut = 15;
  constexpr std::string_view kWrapped = "-wrapped";  // NixOS puts such a program behind a script with its name
  const std::string first = arguments.substr(0, arguments.find('\0'));
  std::string file = first.substr(first.rfind('/') + 1);  // npos + 1 is 0
  if (file.size() > kWrapped.size() + 1 && file.front() == '.' && file.ends_with(kWrapped))
    file = file.substr(1, file.size() - kWrapped.size() - 1);
  const std::string wrapped = "." + file + std::string(kWrapped);
  if (!file.empty() && (p.name == wrapped.substr(0, kCut) || (p.name.size() >= kCut && file.starts_with(p.name)))) p.name = file;
  p.command = arguments;
  while (!p.command.empty() && p.command.back() == '\0') p.command.pop_back();
  std::ranges::replace(p.command, '\0', ' ');
  if (p.command.empty()) p.command = p.name;
}

// `ps` is on every system, but tells less.
std::string run_ps() {
  std::array<int, 2> ends{};
  if (pipe(ends.data()) != 0) return {};
  const Fd from(ends[0]);
  int to = ends[1];
  fcntl(from.fd, F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t actions;
  pid_t child = -1;
  if (posix_spawn_file_actions_init(&actions) == 0) {
    posix_spawn_file_actions_adddup2(&actions, to, STDOUT_FILENO);
    if (to != STDOUT_FILENO) posix_spawn_file_actions_addclose(&actions, to);
    std::vector<std::string> arguments{"ps", "-A"};
    for (const std::string &column : kPsColumns) arguments.insert(arguments.end(), {"-o", column + "="});
    std::vector<char *> list;
    for (std::string &argument : arguments) list.push_back(argument.data());
    list.push_back(nullptr);
    if (posix_spawnp(&child, "ps", &actions, nullptr, list.data(), environ) != 0) child = -1;
    posix_spawn_file_actions_destroy(&actions);
  }
  close(to);
  if (child < 0) return {};
  constexpr std::size_t kMost = std::size_t{8} << 20;
  std::string text = read_all(from.fd, kMost);
  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
  return text;
}

}  // namespace

std::optional<Stat> parse_stat(std::string_view line) {
  const std::size_t open = line.find('('), close = line.rfind(')');
  if (open == std::string_view::npos || close == std::string_view::npos || close < open) return std::nullopt;
  const auto rest = words(line.substr(close + 1));
  // Counted from the state, which is the third in proc_pid_stat(5).
  constexpr std::size_t kParent = 1, kFlags = 6, kUser = 11, kSystem = 12, kNice = 16, kThreads = 17, kStarted = 19;
  if (rest.size() <= kStarted) return std::nullopt;
  Stat out;
  out.name = line.substr(open + 1, close - open - 1);
  out.state = rest[0][0];
  out.parent = number<pid_t>(rest[kParent]);
  out.flags = whole(rest[kFlags]);
  out.ticks = whole(rest[kUser]) + whole(rest[kSystem]);
  out.nice = number<int>(rest[kNice]);
  out.threads = number<int>(rest[kThreads]);
  out.started = whole(rest[kStarted]);
  return out;
}

const std::vector<std::string> kPsColumns{"pid", "ppid", "uid", "nice", "rss", "time", "state", "args"};

double parse_ps_time(std::string_view time) {
  double days = 0;
  if (const std::size_t dash = time.find('-'); dash != std::string_view::npos) {
    days = static_cast<double>(whole(time.substr(0, dash)));
    time.remove_prefix(dash + 1);
  }
  double seconds = 0;
  constexpr double kMinute = 60, kDay = 24 * 60 * 60;
  while (true) {
    const std::size_t colon = std::min(time.find(':'), time.size());
    seconds = seconds * kMinute + number<double>(time.substr(0, colon));
    if (colon == time.size()) break;
    time.remove_prefix(colon + 1);
  }
  return days * kDay + seconds;
}

std::vector<Process> parse_ps(const std::string &text) {
  std::vector<Process> out;
  for (std::string_view rest = text; !rest.empty();) {
    const std::string_view line = next_line(rest);
    const auto all = words(line);
    if (all.size() < kPsColumns.size()) continue;
    Process p;
    p.pid = number<pid_t>(all[0]);
    if (p.pid <= 0) continue;
    p.parent = number<pid_t>(all[1]);
    p.user = number<uid_t>(all[2]);
    p.nice = number<int>(all[3]);
    p.memory = whole(all[4]) * kKibi;
    p.seconds = parse_ps_time(all[5]);
    p.state = all[6][0];
    p.command = line.substr(static_cast<std::size_t>(all[7].data() - line.data()));
    const std::string file(all[7]);
    p.name = file.substr(file.rfind('/') + 1);
    out.push_back(std::move(p));
  }
  return out;
}

bool is_there(pid_t pid, std::uint64_t started) {
  if (pid <= 1) return false;
  if (started == 0) return kill(pid, 0) == 0 || errno == EPERM;  // there is no /proc
  const auto stat = parse_stat(read_file("/proc/" + std::to_string(pid) + "/stat"));
  constexpr char kZombie = 'Z';
  return stat && stat->started == started && stat->state != kZombie;
}

Sampler::Sampler(fs::path proc, fs::path sys) : proc_(std::move(proc)), sys_(std::move(sys)) {}
Sampler::~Sampler() = default;

Snapshot Sampler::take() {
  Snapshot out;
  out.when = std::chrono::steady_clock::now();
  processes(out);
  system(out);
  drives(out);
  links(out);
  cards(out);
  return out;
}

const std::string &Sampler::owner(uid_t user) {
  const auto [it, is_new] = owners_.try_emplace(user);
  if (is_new) {
    passwd entry{}, *found = nullptr;
    std::vector<char> room(16 * kKibi);
    if (getpwuid_r(user, &entry, room.data(), room.size(), &found) == 0 && found) it->second = found->pw_name;
    else it->second = std::to_string(user);
  }
  return it->second;
}

void Sampler::processes(Snapshot &out) {
  static const double ticks = static_cast<double>(std::max(sysconf(_SC_CLK_TCK), 1L));
  static const auto page = static_cast<std::uint64_t>(std::max(sysconf(_SC_PAGESIZE), 1L));
  constexpr std::uint64_t kKernelThread = 0x00200000;  // PF_KTHREAD
  for (const std::string &name : names_in(proc_)) {
    const pid_t pid = number<pid_t>(name);
    if (pid <= 0) continue;
    const fs::path folder = proc_ / name;
    const auto stat = parse_stat(read_file(folder / "stat"));
    struct stat owner_of {};
    if (!stat || stat->flags & kKernelThread || ::stat(folder.c_str(), &owner_of) != 0) continue;  // it may have just ended
    Process p;
    p.pid = pid;
    p.parent = stat->parent;
    p.started = stat->started;
    p.name = stat->name;
    p.state = stat->state;
    p.nice = stat->nice;
    p.threads = stat->threads;
    p.seconds = static_cast<double>(stat->ticks) / ticks;
    p.user = owner_of.st_uid;
    const std::string memory = read_file(folder / "statm");
    if (const auto pages = words(memory); pages.size() > 2) {
      const std::uint64_t resident = whole(pages[1]), shared = whole(pages[2]);
      p.memory = (resident - std::min(shared, resident)) * page;
    }
    constexpr std::size_t kMostArguments = 4096;
    name_from_command(p, read_file(folder / "cmdline", kMostArguments));
    if (p.user == getuid()) {
      const std::string moved = read_file(folder / "io");
      p.disk = whole(field(moved, "read_bytes")) + whole(field(moved, "write_bytes"));
      p.graphics_seconds = graphics_seconds(pid);
    }
    out.processes.push_back(std::move(p));
  }
  if (out.processes.empty()) out.processes = parse_ps(run_ps());
  for (Process &p : out.processes) p.owner = owner(p.user);
}

// See drm-usage-stats in the kernel's documentation. The proprietary driver of NVIDIA has nothing here.
double Sampler::graphics_seconds(pid_t pid) const {
  const fs::path folder = proc_ / std::to_string(pid);
  std::set<std::string, std::less<>> seen;  // the same card may be opened several times
  double sum = 0;
  std::error_code error;
  for (fs::directory_iterator it(folder / "fd", error), end; !error && it != end; it.increment(error)) {
    std::array<char, 32> target{};
    const ssize_t length = readlink(it->path().c_str(), target.data(), target.size());
    if (length <= 0 || !std::string_view(target.data(), static_cast<std::size_t>(length)).starts_with("/dev/dri/")) continue;
    const std::string text = read_file(folder / "fdinfo" / it->path().filename());
    const std::string client = std::string(field(text, "drm-pdev")) + std::string(field(text, "drm-client-id"));
    if (client.empty() || !seen.insert(client).second) continue;
    for (std::string_view rest = text; !rest.empty();) {
      const std::string_view line = next_line(rest);
      if (line.starts_with("drm-engine-") && !line.starts_with("drm-engine-capacity-"))
        sum += static_cast<double>(whole(line.substr(std::min(line.find(':') + 1, line.size())))) / kNano;
    }
  }
  return sum;
}

void Sampler::system(Snapshot &out) const {
  const std::string stat = read_file(proc_ / "stat");
  for (std::string_view rest = stat; !rest.empty();) {
    const std::string_view line = next_line(rest);
    if (!line.starts_with("cpu")) break;
    const auto all = words(line);
    Work work;
    constexpr std::size_t kIdle = 4, kWaiting = 5, kLast = 8;  // guests are counted in others already
    for (std::size_t i = 1; i < all.size() && i <= kLast; ++i) {
      const std::uint64_t ticks = whole(all[i]);
      work.all += ticks;
      if (i != kIdle && i != kWaiting) work.busy += ticks;
    }
    out.processors.push_back(work);
  }
  const std::string memory = read_file(proc_ / "meminfo");
  const auto bytes = [&memory](std::string_view name) { return whole(field(memory, name)) * kKibi; };
  out.memory = bytes("MemTotal");
  out.available = bytes("MemAvailable");
  out.cached = bytes("Cached") + bytes("SReclaimable");
  out.swap = bytes("SwapTotal");
  out.swap_free = bytes("SwapFree");
  if (out.memory == 0) {
    const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page > 0) out.memory = static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page);
    std::uint64_t used = 0;
    for (const Process &p : out.processes) used += p.memory;
    out.available = out.memory - std::min(used, out.memory);
  }
  out.up = number<double>(read_file(proc_ / "uptime"));
  std::uint64_t kilohertz = 0, count = 0;
  for (const std::string &name : names_in(sys_ / "devices/system/cpu")) {
    if (!name.starts_with("cpu") || name.size() < 4 || name[3] < '0' || name[3] > '9') continue;
    if (const std::uint64_t now = whole_in(sys_ / "devices/system/cpu" / name / "cpufreq/scaling_cur_freq")) {
      kilohertz += now;
      ++count;
    }
  }
  if (count > 0) out.megahertz = static_cast<double>(kilohertz / count) / kMilli;
  out.degrees = processor_degrees();
}

std::optional<double> Sampler::processor_degrees() const {
  constexpr std::array<std::string_view, 5> kSensors{"k10temp", "coretemp", "zenpower", "cpu_thermal", "x86_pkg_temp"};
  for (const std::string &name : names_in(sys_ / "class/hwmon")) {
    const fs::path sensor = sys_ / "class/hwmon" / name;
    if (std::ranges::find(kSensors, first_line(sensor / "name")) == kSensors.end()) continue;
    if (const std::uint64_t milli = whole_in(sensor / "temp1_input")) return static_cast<double>(milli) / kMilli;
  }
  return std::nullopt;
}

void Sampler::drives(Snapshot &out) const {
  const std::string text = read_file(proc_ / "diskstats");
  for (std::string_view rest = text; !rest.empty();) {
    const auto all = words(next_line(rest));
    constexpr std::size_t kName = 2, kRead = 5, kWritten = 9, kBusy = 12;
    constexpr std::uint64_t kSector = 512;  // here, whatever the drive has
    if (all.size() <= kBusy) continue;
    Drive drive;
    drive.id = all[kName];
    const fs::path device = sys_ / "block" / drive.id;
    std::error_code error;
    // Only what one can touch: not parts, loops, or what is put together from others.
    if (!fs::exists(device / "device", error)) continue;
    drive.size = whole_in(device / "size") * kSector;
    if (drive.size == 0) continue;  // a card reader without a card
    drive.name = first_line(device / "device/model");
    if (drive.name.empty()) drive.name = first_line(device / "device/name");
    drive.read = whole(all[kRead]) * kSector;
    drive.written = whole(all[kWritten]) * kSector;
    drive.busy = static_cast<double>(whole(all[kBusy])) / kMilli;
    out.drives.push_back(std::move(drive));
  }
}

void Sampler::links(Snapshot &out) const {
  for (const std::string &name : names_in(sys_ / "class/net")) {
    const fs::path link = sys_ / "class/net" / name;
    std::error_code error;
    if (!fs::exists(link / "device", error)) continue;  // bridges, tunnels, and the way to oneself
    if (first_line(link / "operstate") == "down") continue;
    out.links.push_back({name, whole_in(link / "statistics/rx_bytes"), whole_in(link / "statistics/tx_bytes")});
  }
}

void Sampler::cards(Snapshot &out) {
  for (const std::string &name : names_in(sys_ / "class/drm")) {
    if (!name.starts_with("card") || name.find('-') != std::string::npos) continue;
    const fs::path device = sys_ / "class/drm" / name / "device";
    if (first_line(device / "power/runtime_status") == "suspended") continue;  // looking would wake it
    std::error_code error;
    Card card;
    card.id = fs::canonical(device, error).filename().string();
    const std::string vendor = first_line(device / "vendor");
    constexpr double kPercent = 100;
    if (const std::string busy = first_line(device / "gpu_busy_percent"); !busy.empty()) {
      card.name = vendor == "0x1002" ? "AMD Radeon" : name;
      card.busy = std::min(static_cast<double>(whole(busy)) / kPercent, 1.0);
      card.used = whole_in(device / "mem_info_vram_used");
      card.all = whole_in(device / "mem_info_vram_total");
      for (const std::string &sensor : names_in(device / "hwmon")) {
        const fs::path folder = device / "hwmon" / sensor;
        if (const std::uint64_t milli = whole_in(folder / "temp1_input")) card.degrees = static_cast<double>(milli) / kMilli;
        constexpr double kMicro = 1e6;
        for (const char *file : {"power1_average", "power1_input"})
          if (const std::uint64_t micro = whole_in(folder / file)) card.watts = static_cast<double>(micro) / kMicro;
      }
      out.cards.push_back(std::move(card));
    } else if (vendor == "0x10de" && !error) {
      if (!nvidia_) nvidia_ = std::make_unique<Nvidia>();
      if (nvidia_->read(card, out.processes)) out.cards.push_back(std::move(card));
    }
  }
}

}  // namespace nexo
