// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>
#include <signal.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <filesystem>
#include <sstream>

#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "menus.hpp"
#include "side_list.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr int kWidth = 1000, kHeight = 680, kLeastWidth = 640, kLeastHeight = 440;
constexpr int kBar = 56, kKey = 36, kGap = 8, kSideWidth = 190;
constexpr int kLowPriority = 10;
constexpr const char *kFile = "monitor.conf";
constexpr std::array<int, 4> kSpeeds{500, 1000, 4000, 0};

// Without these the session ends or can't be used.
bool is_of_the_desktop(const std::string &name) {
  constexpr std::array<std::string_view, 11> kNames{"Xorg", "X", "Xlibre", "Xwayland", "nexowm", "nexo-session", "nexo-taskbar",
                                                    "nexo-desktop", "dbus-daemon", "dbus-broker", "systemd"};
  return std::ranges::find(kNames, name) != kNames.end();
}

double heat_of(double value, double hot) { return std::clamp(value / hot, 0.0, 1.0); }

constexpr double kMuchDisk = 100.0 * 1024 * 1024;  // bytes a second

Line::Cell processor_cell(double share) {
  std::array<char, 32> text{};
  constexpr double kPercent = 100;
  std::snprintf(text.data(), text.size(), "%.1f%%", share * kPercent);
  return {text.data(), share < 0.0005 ? 0 : heat_of(share, 0.5)};
}
Line::Cell memory_cell(std::uint64_t bytes, std::uint64_t all) {
  constexpr double kMuch = 0.25;
  return {nde::size_text(bytes), all > 0 ? heat_of(static_cast<double>(bytes) / static_cast<double>(all), kMuch) : 0};
}
Line::Cell disk_cell(double rate) {
  constexpr double kLeast = 1024;
  return rate < kLeast ? Line::Cell{"–"} : Line::Cell{rate_text(rate), heat_of(rate, kMuchDisk)};
}
Line::Cell graphics_cell(double share) {
  constexpr double kLeast = 0.005;
  return share < kLeast ? Line::Cell{"–"} : Line::Cell{percent_text(share), heat_of(share, 1)};
}

std::string state_text(const Process &p, bool hangs) {
  if (hangs) return _("Not responding");
  if (p.state == 'T') return _("Paused");
  if (p.state == 'Z') return _("Ended");
  if (p.nice >= kLowPriority) return _("Low priority");
  return {};
}

// Where not all columns fit, the figures matter more; a state that is something special goes behind the name.
void leave_out_state(std::vector<Column> &columns, std::vector<Line> &lines) {
  columns.erase(columns.begin() + 1);
  for (Line &line : lines) {
    if (line.heading) continue;
    if (!line.cells[1].text.empty()) line.cells[0].text += " – " + line.cells[1].text;
    line.cells.erase(line.cells.begin() + 1);
    line.warns = false;
  }
}

Key key_of(const Process &p, bool group = false) { return {p.pid, p.started, group}; }

}  // namespace

MonitorWindow::MonitorWindow() : N_Double_Window(kWidth, kHeight), settings_([this] { redraw(); }) {
  xclass("nexo-monitor");
  copy_label(_("Task Manager"));
  color(N_Relief::color(RELIEF_PLANE));
  read_options();
  apps_.load(nde::data_folders(), nde::AppContext::from_environment());

  side_ = new nde::SideList(0, 0, kSideWidth, kHeight, [this](int page) { show_page(page); });
  side_->add_place(_("Processes"), {"view-list-symbolic", "view-list"});
  side_->add_place(_("Performance"), {"utilities-system-monitor-symbolic", "power-profile-performance-symbolic", "computer-symbolic"});
  side_->add_place(_("Details"), {"view-list-details-symbolic", "view-more-symbolic", "view-list-details"});
  if (nde::has_program("nexo-settings")) side_->add_place(_("Startup programs"), {"system-run-symbolic", "system-run"});

  auto *search = new N_Search_Input(0, 0, 10, kKey);
  search->placeholder(_("Search"));
  search_ = search;
  search_->when(NTK_WHEN_CHANGED);
  search_->copy_tooltip(_("Find by name, command or number"));
  search_->on([this] {
    table().to_top();
    refill();
  });
  start_ = new N_Button(0, 0, 10, kKey);
  start_->copy_label(_("Run…"));
  start_->on([this] { start_program(); });
  end_ = new N_Button(0, 0, 10, kKey);
  end_->copy_label(_("End task"));
  end_->on([this] { end_chosen(); });
  more_ = new N_Button(0, 0, kKey, kKey);
  N_Relief::style(more_, RELIEF_STYLE_QUIET);
  more_->labelcolor(N_Relief::color(RELIEF_TEXT));
  constexpr int kSymbol = 18;
  more_->image(nde::find_icon("open-menu-symbolic", kSymbol));
  more_->copy_tooltip(_("Menu"));
  more_->on([this] { more_menu(); });

  const Table::Host host{.chosen = [this] { chosen_changed(); },
                         .sort = [this](int column) { sort(column); },
                         .fold = [this](const Key &key) {
                           const std::pair id{key.pid, key.started};
                           if (open_.erase(id) == 0) open_.insert(id);
                           refill();
                         },
                         .menu = [this](int x, int y) { open_menu(x, y); }};
  processes_ = new Table(0, 0, 10, 10, host);
  details_ = new Table(0, 0, 10, 10, host);
  performance_ = new Performance(0, 0, 10, 10, each_, [this](bool each) {
    each_ = each;
    save_options();
  });

  stuck_ = new N_Box(0, 0, 10, 10);
  stuck_->box(NTK_FLAT_BOX);
  stuck_->color(N_Relief::color(RELIEF_WELL));
  stuck_->labelcolor(N_Relief::color(RELIEF_TEXT));
  stuck_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  force_ = new N_Button(0, 0, 10, 10);
  force_->copy_label(_("End by force"));
  N_Relief::style(force_, RELIEF_STYLE_DANGER);
  force_->on([this] {
    if (const auto ending = std::exchange(ending_, std::nullopt)) end_by_force(ending->name, ending->processes, false);
    look_at_ending();
  });
  leave_ = new N_Button(0, 0, 10, 10);
  leave_->copy_label(_("Leave it"));
  leave_->on([this] {
    ending_.reset();
    look_at_ending();
  });
  for (N_Widget *widget : {static_cast<N_Widget *>(stuck_), static_cast<N_Widget *>(force_), static_cast<N_Widget *>(leave_)}) widget->hide();
  end();
  resizable(processes_);
  size_range(kLeastWidth, kLeastHeight);
  side_->choose(static_cast<int>(page_));
  show_page(static_cast<int>(page_));
  hardware_task_ = N_Task::run([] { return nde::read_hardware(); },
                               [this](const nde::HardwareInfo &info) { performance_->hardware(info); }, this);
  tick();
}

MonitorWindow::~MonitorWindow() {
  Ntk::remove_timeout(on_tick, this);
  task_.cancel();
  hardware_task_.cancel();
}

// --- options ---------------------------------------------------------------------

void MonitorWindow::read_options() {
  const auto number = [](const std::string &text, int most, int otherwise) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && value >= 0 && value <= most ? value : otherwise;
  };
  nde::read_lines(nde::config_file(kFile), [&](std::string_view name, const std::string &value) {
    if (name == "page") page_ = static_cast<Page>(number(value, static_cast<int>(Page::Details), 0));
    else if (name == "sort") order_.by = number(value, ByGraphics, ByName);
    else if (name == "down") order_.down = value == "1";
    else if (name == "details-sort") details_order_.by = number(value, ByCommand, ByName);
    else if (name == "details-down") details_order_.down = value == "1";
    else if (name == "each-processor") each_ = value == "1";
    else if (name == "every" && std::ranges::find(kSpeeds, number(value, kSpeeds[2], -1)) != kSpeeds.end())
      every_ = number(value, kSpeeds[2], every_);
  });
  if (every_ == 0) every_ = kSpeeds[1];  // stopping is for a moment
}

void MonitorWindow::save_options() const {
  std::ostringstream out;
  out << "page=" << static_cast<int>(page_) << "\nsort=" << order_.by << "\ndown=" << order_.down << "\ndetails-sort=" << details_order_.by
      << "\ndetails-down=" << details_order_.down << "\neach-processor=" << each_ << "\nevery=" << every_ << '\n';
  if (!nde::write_file(nde::config_file(kFile), out.str())) std::fputs("nexo-monitor: the options can't be saved\n", stderr);
}

// --- the page ----------------------------------------------------------------------

void MonitorWindow::place() {
  constexpr int kStartWidth = 110, kEndWidth = 130, kMostSearch = 340, kStuck = 52, kForceWidth = 140, kLeaveWidth = 110;
  constexpr int kLeastWithNames = 880;
  const bool narrow = w() < kLeastWithNames;
  const int side = narrow ? nde::SideList::kCompactWidth : kSideWidth;
  side_->compact(narrow);
  side_->resize(0, 0, side, h());
  int right = w() - kGap;
  const int top = (kBar - kKey) / 2, left = side + kGap;
  const auto put = [&](N_Widget *widget, int width) {
    right -= width;
    widget->resize(right, top, width, kKey);
    right -= kGap;
  };
  put(more_, kKey);
  if (end_->visible()) put(end_, kEndWidth);
  put(start_, kStartWidth);
  search_->resize(left, top, std::clamp(right - left, 1, kMostSearch), kKey);
  const bool stuck = stuck_->visible() != 0;
  const int below = h() - (stuck ? kStuck : 0);
  for (N_Widget *page : {static_cast<N_Widget *>(processes_), static_cast<N_Widget *>(details_), static_cast<N_Widget *>(performance_)})
    page->resize(side, kBar, w() - side, below - kBar);
  stuck_->resize(side, below, w() - side, kStuck);
  const int middle = below + (kStuck - kKey) / 2;
  leave_->resize(w() - kGap - kLeaveWidth, middle, kLeaveWidth, kKey);
  force_->resize(leave_->x() - kGap - kForceWidth, middle, kForceWidth, kKey);
}

void MonitorWindow::resize(int x, int y, int w, int h) {
  N_Double_Window::resize(x, y, w, h);
  if (!leave_) return;  // still being made
  place();
  refill();  // other columns may fit
  redraw();
}

void MonitorWindow::show_page(int page) {
  if (static_cast<Page>(page) == Page::Startup) {
    if (nde::launch({"nexo-settings", "--page=startup"}, {}) != 0) std::fputs("nexo-monitor: nexo-settings doesn't start\n", stderr);
    side_->choose(static_cast<int>(page_));
    return;
  }
  const bool other = static_cast<Page>(page) != page_;
  page_ = static_cast<Page>(page);
  if (other) save_options();
  processes_->hide();
  details_->hide();
  performance_->hide();
  const bool list = page_ != Page::Performance;
  if (page_ == Page::Processes) processes_->show();
  else if (page_ == Page::Details) details_->show();
  else performance_->show();
  if (list) search_->show();
  else search_->hide();
  if (list) end_->show();
  else end_->hide();
  place();
  refill();
  if (list) table().take_focus();
  redraw();
}

// --- figures ------------------------------------------------------------------------

void MonitorWindow::on_tick(void *self) { static_cast<MonitorWindow *>(self)->tick(); }

void MonitorWindow::tick() {
  constexpr double kThousand = 1000, kFirst = 0.3;  // use is known with the second look
  if (every_ > 0) Ntk::repeat_timeout(last_ ? every_ / kThousand : kFirst, on_tick, this);
  if (reading_) return;  // a slow system; the next one will do
  reading_ = true;
  task_ = N_Task::run([sampler = sampler_] { return std::make_shared<Snapshot>(sampler->take()); },
                      [this](std::shared_ptr<Snapshot> snapshot) { take(std::move(snapshot)); }, this);
}

void MonitorWindow::take(std::shared_ptr<Snapshot> snapshot) {
  reading_ = false;
  groups_.clear();  // they point into what goes now
  now_ = compare(last_.get(), *snapshot);
  last_ = std::move(snapshot);
  groups_ = group(now_.processes, windows_.look(apps_), getuid());
  performance_->add(now_);
  refill();
  look_at_ending();
}

bool MonitorWindow::matches(const Running &r, const std::string &name) const {
  const std::string wanted = nde::plain(search_->value());
  if (wanted.empty()) return true;
  for (const std::string &text : {name, r.process.name, r.process.command, std::to_string(r.process.pid)})
    if (nde::plain(text).find(wanted) != std::string::npos) return true;
  return false;
}

void MonitorWindow::refill() {
  if (page_ == Page::Processes) fill_processes();
  else if (page_ == Page::Details) fill_details();
  chosen_changed();
}

namespace {

// The order of two lines by what the user has chosen; by name where that is equal.
template <typename Thing>
bool is_before(const Thing &a, const Thing &b, bool down, const auto &value, const std::string &a_name, const std::string &b_name) {
  const auto first = value(a), second = value(b);
  if (first < second) return !down;
  if (second < first) return down;
  return a_name < b_name;
}

}  // namespace

void MonitorWindow::fill_processes() {
  const Snapshot &s = now_.snapshot;
  const double memory = s.memory > 0 ? 1 - static_cast<double>(std::min(s.available, s.memory)) / static_cast<double>(s.memory) : 0;
  std::vector<Column> columns{{ByName, _("Name"), "", 0, false},
                              {ByState, _("State"), "", 130, false},
                              {ByProcessor, _("Processor"), percent_text(now_.processor), 100, true, now_.processor},
                              {ByMemory, _("Memory"), percent_text(memory), 110, true, memory},
                              {ByDisk, _("Drive"), percent_text(now_.disk), 110, true, now_.disk}};
  if (!s.cards.empty()) columns.push_back({ByGraphics, _("Graphics"), percent_text(now_.graphics), 100, true, now_.graphics});

  std::vector<const Group *> order;
  for (const Group &g : groups_)
    if (std::ranges::any_of(g.members, [&](const Running *r) { return matches(*r, g.name); })) order.push_back(&g);
  std::map<const Group *, std::string> names;
  for (const Group *g : order) names[g] = nde::plain(g->name);
  const auto by = [&](const auto &value) {
    std::ranges::stable_sort(order, [&](const Group *a, const Group *b) { return is_before(a, b, order_.down, value, names[a], names[b]); });
  };
  switch (order_.by) {
    case ByState: by([](const Group *g) { return state_text(g->members[0]->process, g->hangs); }); break;
    case ByProcessor: by([](const Group *g) { return g->usage.processor; }); break;
    case ByMemory: by([](const Group *g) { return g->usage.memory; }); break;
    case ByDisk: by([](const Group *g) { return g->usage.disk; }); break;
    case ByGraphics: by([](const Group *g) { return g->usage.graphics; }); break;
    default: by([&names](const Group *g) { return names[g]; }); break;
  }

  std::vector<Line> lines;
  const auto cells = [&s](std::string name, std::string state, const Usage &usage) {
    return std::vector<Line::Cell>{{std::move(name)}, {std::move(state)}, processor_cell(usage.processor), memory_cell(usage.memory, s.memory),
                                   disk_cell(usage.disk), graphics_cell(usage.graphics)};
  };
  const std::array<std::pair<Kind, const char *>, 3> kinds{
      {{Kind::App, _("Programs (%d)")}, {Kind::Background, _("In the background (%d)")}, {Kind::System, _("Of the system (%d)")}}};
  for (const auto &[kind, title] : kinds) {
    const auto count = static_cast<int>(std::ranges::count(order, kind, &Group::kind));
    if (count == 0) continue;
    lines.push_back({.key = {}, .heading = true, .icon = {}, .cells = {{nde::format(title, count)}}});
    for (const Group *g : order) {
      if (g->kind != kind) continue;
      const Process &head = g->members[0]->process;
      const bool several = g->members.size() > 1, open = several && open_.contains({head.pid, head.started});
      Line line;
      line.key = key_of(head, true);
      line.fold = !several ? Line::Fold::Never : open ? Line::Fold::Open : Line::Fold::Closed;
      line.warns = g->hangs;
      line.icon = !g->icon.empty() ? g->icon : kind == Kind::App ? "" : "system-run";
      line.cells = cells(nde::printable(g->name) + (several ? " (" + std::to_string(g->members.size()) + ")" : ""), state_text(head, g->hangs), g->usage);
      lines.push_back(std::move(line));
      if (!open) continue;
      for (const Running *r : g->members) {
        Line member;
        member.key = key_of(r->process);
        member.inside = true;
        member.cells = cells(nde::printable(r->process.name) + "  " + std::to_string(r->process.pid), state_text(r->process, false), r->usage);
        lines.push_back(std::move(member));
      }
    }
  }
  if (!processes_->has_room(columns)) leave_out_state(columns, lines);
  processes_->set(std::move(columns), std::move(lines), order_.by, order_.down);
}

void MonitorWindow::fill_details() {
  std::vector<Column> columns{{ByName, _("Name"), "", 0, false},        {ByState, _("State"), "", 100, false},
                              {ByNumber, _("Number"), "", 80, true},    {ByOwner, _("User"), "", 100, false},
                              {ByProcessor, _("Processor"), "", 90, true}, {ByMemory, _("Memory"), "", 95, true},
                              {ByCommand, _("Command"), "", 170, false}};
  std::vector<const Running *> order;
  for (const Running &r : now_.processes)
    if (matches(r)) order.push_back(&r);
  const auto by = [&](const auto &value) {
    std::ranges::stable_sort(order, [&](const Running *a, const Running *b) {
      return is_before(a, b, details_order_.down, value, a->process.name, b->process.name);
    });
  };
  switch (details_order_.by) {
    case ByState: by([](const Running *r) { return state_text(r->process, false); }); break;
    case ByProcessor: by([](const Running *r) { return r->usage.processor; }); break;
    case ByMemory: by([](const Running *r) { return r->usage.memory; }); break;
    case ByNumber: by([](const Running *r) { return r->process.pid; }); break;
    case ByOwner: by([](const Running *r) { return r->process.owner; }); break;
    case ByCommand: by([](const Running *r) { return r->process.command; }); break;
    default: by([](const Running *r) { return nde::plain(r->process.name); }); break;
  }
  std::vector<Line> lines;
  for (const Running *r : order) {
    Line line;
    line.key = key_of(r->process);
    line.icon = "system-run";
    line.cells = {{nde::printable(r->process.name)}, {state_text(r->process, false)}, {std::to_string(r->process.pid)}, {nde::printable(r->process.owner)},
                  processor_cell(r->usage.processor), memory_cell(r->usage.memory, now_.snapshot.memory), {nde::printable(r->process.command)}};
    lines.push_back(std::move(line));
  }
  if (!details_->has_room(columns)) leave_out_state(columns, lines);
  details_->set(std::move(columns), std::move(lines), details_order_.by, details_order_.down);
}

void MonitorWindow::sort(int column) {
  Order &order = page_ == Page::Details ? details_order_ : order_;
  const bool numbers = column == ByProcessor || column == ByMemory || column == ByDisk || column == ByGraphics;
  order = order.by == column ? Order{column, !order.down} : Order{column, numbers};  // the most first
  table().to_top();
  refill();
  save_options();
}

void MonitorWindow::chosen_changed() {
  if (page_ != Page::Performance && table().chosen()) end_->activate();
  else end_->deactivate();
}

// --- doing something with them -------------------------------------------------------

const Running *MonitorWindow::find(const Key &key) const {
  const auto it = std::ranges::find_if(now_.processes, [&key](const Running &r) { return key_of(r.process, key.group) == key; });
  return it == now_.processes.end() ? nullptr : &*it;
}

std::vector<Key> MonitorWindow::under(const Key &key) const {
  if (key.group)
    for (const Group &g : groups_)
      if (key_of(g.members[0]->process, true) == key) {
        std::vector<Key> out;
        for (const Running *r : g.members) out.push_back(key_of(r->process));
        return out;
      }
  return {{key.pid, key.started, false}};
}

std::string MonitorWindow::name_of(const Key &key) const {
  if (key.group)
    for (const Group &g : groups_)
      if (key_of(g.members[0]->process, true) == key) return nde::printable(g.name);
  const Running *r = find(key);
  return r ? nde::printable(r->process.name) : std::string();
}

bool MonitorWindow::may(const std::vector<Key> &processes, const std::string &name) const {
  const bool ours = std::ranges::any_of(processes, [this](const Key &key) {
    const Running *r = find(key);
    return r && is_of_the_desktop(r->process.name);
  });
  return !ours || n_choice(_("%s is a part of the desktop. Without it, the session may end and unsaved work be lost."), _("Cancel"), _("End it all the same"),
                           nullptr, name.c_str()) == 1;
}

// The windows are closed first, so the program can ask what to save. One without gets SIGTERM.
void MonitorWindow::end_chosen() {
  const Key *chosen = table().chosen();
  if (!chosen) return;
  const Key key = *chosen;
  const std::string name = name_of(key);
  const std::vector<Key> processes = under(key);
  if (!may(processes, name)) return;
  const auto it = std::ranges::find_if(groups_, [&key](const Group &g) { return key.group && key_of(g.members[0]->process, true) == key; });
  if (it != groups_.end() && it->hangs) return end_by_force(name, processes, true);
  std::set<pid_t> numbers;
  for (const Key &k : processes) numbers.insert(k.pid);
  if (!key.group || !windows_.close(numbers)) send(processes, SIGTERM);
  constexpr auto kPatience = std::chrono::seconds(4);
  ending_ = Ending{name, processes, std::chrono::steady_clock::now() + kPatience};
  look_at_ending();
}

void MonitorWindow::end_by_force(const std::string &name, const std::vector<Key> &processes, bool ask) {
  if (ask && n_choice(_("End %s by force? What isn't saved is lost."), _("Cancel"), _("End by force"), nullptr, name.c_str()) != 1) return;
  send(processes, SIGKILL);
}

void MonitorWindow::send(const std::vector<Key> &processes, int signal) {
  std::vector<std::string> others{"pkexec", "kill", "-s", signal == SIGKILL ? "KILL" : "TERM"};
  const std::size_t none = others.size();
  for (const Key &key : processes) {
    if (!is_there(key.pid, key.started)) continue;  // the number may be another one's by now
    if (kill(key.pid, signal) == 0 || errno == ESRCH) continue;
    if (errno == EPERM && (signal == SIGTERM || signal == SIGKILL)) others.push_back(std::to_string(key.pid));
  }
  if (others.size() == none) return;
  // They are the system's: an administrator may, after the password.
  if (!nde::has_program("pkexec") || nde::launch(others, {}) != 0)
    n_alert(_("This belongs to another user, and you may not end it."));
}

void MonitorWindow::lower(const std::vector<Key> &processes) {
  for (const Key &key : processes)
    if (is_there(key.pid, key.started) && setpriority(PRIO_PROCESS, static_cast<id_t>(key.pid), kLowPriority) != 0)
      std::fprintf(stderr, "nexo-monitor: setpriority: %s\n", std::strerror(errno));
}

void MonitorWindow::look_at_ending() {
  if (ending_) {
    std::erase_if(ending_->processes, [](const Key &key) { return !is_there(key.pid, key.started); });
    if (ending_->processes.empty()) ending_.reset();
  }
  const bool stuck = ending_ && std::chrono::steady_clock::now() >= ending_->until;
  if (stuck) stuck_->copy_label(("   " + nde::format(_("%s doesn't end. It may be asking something in its window."), ending_->name)).c_str());
  if (stuck == (stuck_->visible() != 0)) return;
  for (N_Widget *widget : {static_cast<N_Widget *>(stuck_), static_cast<N_Widget *>(force_), static_cast<N_Widget *>(leave_)}) {
    if (stuck) widget->show();
    else widget->hide();
  }
  place();
  redraw();
}

void MonitorWindow::start_program() {
  const char *command = n_input(_("Command to run:"));
  if (!command || !*command) return;
  if (const int error = nde::launch({"sh", "-c", command}, {})) n_alert(_("\"%s\" can't be started: %s"), command, std::strerror(error));
}

void MonitorWindow::open_menu(int x, int y) {
  const Key *chosen = table().chosen();
  const Running *running = chosen ? find(*chosen) : nullptr;
  if (!running) return;
  const Key key = *chosen;
  const Process process = running->process;
  const std::vector<Key> processes = under(key);
  const std::string name = name_of(key);
  const bool desktop = std::ranges::any_of(processes, [this](const Key &k) {
    const Running *r = find(k);
    return r && is_of_the_desktop(r->process.name);
  });
  const bool mine = process.user == getuid();
  nde::Menu menu;
  menu.add(_("End task"), "process-stop-symbolic", [this] { end_chosen(); });
  menu.show_key(NTK_Delete);
  menu.add(_("End by force…"), "edit-delete-symbolic", [&] {
    if (may(processes, name)) end_by_force(name, processes, true);
  });
  menu.divider();
  const bool paused = process.state == 'T';
  menu.add(paused ? _("Continue") : _("Pause"), paused ? "media-playback-start-symbolic" : "media-playback-pause-symbolic", [&] { send(processes, paused ? SIGCONT : SIGSTOP); });
  if (!mine || (desktop && !paused) || process.pid == getpid()) menu.disable_last();
  menu.add(_("Lower its priority"), "go-down-symbolic", [&] { lower(processes); });
  if (!mine || process.nice >= kLowPriority) menu.disable_last();
  menu.divider();
  std::error_code error;
  const std::filesystem::path file = std::filesystem::read_symlink("/proc/" + std::to_string(process.pid) + "/exe", error);
  menu.add(_("Show its file"), "folder-open-symbolic", [&file] {
    if (const int failed = nde::launch({"nexo-files", "--", file.string()}, {})) n_alert(_("\"%s\" can't be started: %s"), "nexo-files", std::strerror(failed));
  });
  if (error || !nde::has_program("nexo-files")) menu.disable_last();
  menu.add(_("Copy its command"), "edit-copy-symbolic", [&process] {
    constexpr int kClipboard = 1;
    Ntk::copy(process.command.data(), static_cast<int>(process.command.size()), kClipboard);
  });
  if (page_ == Page::Processes)
    menu.add(_("Show in the details"), "view-list-symbolic", [&] {
      side_->choose(static_cast<int>(Page::Details));
      search_->value("");
      show_page(static_cast<int>(Page::Details));
      details_->choose(key_of(process));
    });
  menu.show_at(x, y, 1, 1);
}

void MonitorWindow::more_menu() {
  nde::Menu menu;
  const std::array<const char *, kSpeeds.size()> names{_("Fast"), _("Normal"), _("Slow"), _("Stopped")};
  menu.begin(_("New figures"), nde::first_icon({"view-refresh-symbolic"}, nde::kMenuIcon));
  for (std::size_t i = 0; i < kSpeeds.size(); ++i)
    menu.add_check(names[i], every_ == kSpeeds[i], [this, i] {
      every_ = kSpeeds[i];
      Ntk::remove_timeout(on_tick, this);
      if (every_ > 0) Ntk::add_timeout(0, on_tick, this);
      save_options();
    });
  menu.end();
  menu.add_check(_("Always on top"), above_ != 0, [this] {
    above_ = !above_;
    windows_.keep_above(n_xid(this), above_);
  });
  menu.show_at(*more_);
}

int MonitorWindow::handle(int event) {
  if (event == NTK_KEYBOARD || event == NTK_SHORTCUT) {
    const int key = Ntk::event_key();
    const bool control = Ntk::event_state(NTK_CTRL) != 0, typing = Ntk::focus() == search_;
    if (control && key == 'f' && page_ != Page::Performance) return search_->take_focus();
    if (control && (key == 'w' || key == 'q')) {
      hide();
      return 1;
    }
    if (control && key >= '1' && key <= '3') {
      side_->choose(key - '1');
      show_page(key - '1');
      return 1;
    }
    if (key == NTK_Delete && !typing && page_ != Page::Performance) {
      end_chosen();
      return 1;
    }
    if (key == NTK_Escape && typing) {
      search_->value("");
      table().take_focus();
      refill();
      return 1;
    }
    if (page_ == Page::Performance && (key == NTK_Up || key == NTK_Down)) {
      performance_->step(key == NTK_Up ? -1 : 1);
      return 1;
    }
  }
  return N_Double_Window::handle(event);
}

}  // namespace nexo
