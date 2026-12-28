// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The pages about power, the clock and printers. The system's own programs do
// the work, so that the system decides who may change what.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <array>
#include <ctime>
#include <set>
#include <utility>

#include "apps.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr double kPatience = 60;  // the system may ask for a password

// The time, which goes on.
class Clock : public N_Box {
 public:
  Clock(int x, int y, int w, int h) : N_Box(x, y, w, h) {
    align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    labelsize(N_Relief::type(RELIEF_TYPE_2XL).size);
    on_second(this);
  }
  ~Clock() override { Ntk::remove_timeout(on_second, this); }
  Clock(const Clock &) = delete;
  Clock &operator=(const Clock &) = delete;

 private:
  static void on_second(void *data) {
    auto *self = static_cast<Clock *>(data);
    tzset();  // the zone may be another one now
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    std::array<char, 128> text{};
    if (localtime_r(&now, &local) && std::strftime(text.data(), text.size(), "%X   %A, %Y-%m-%d", &local) > 0 && (!self->label() || self->label() != std::string(text.data()))) {
      self->copy_label(text.data());
      if (self->parent()) self->parent()->redraw();  // what was there is below it
    }
    constexpr double kOften = 0.5;
    Ntk::add_timeout(kOften, on_second, self);
  }
};

std::string profile_label(const std::string &name) {
  if (name == "power-saver") return _("Save energy");
  if (name == "balanced") return _("Balanced");
  if (name == "performance") return _("Fast");
  return nde::printable(name);
}

// "Europe/Warsaw": the region and the place.
std::pair<std::string, std::string> split_zone(const std::string &zone) {
  const auto slash = zone.find('/');
  return slash == std::string::npos ? std::pair(std::string(), zone) : std::pair(zone.substr(0, slash), zone.substr(slash + 1));
}

std::string readable(std::string name) {
  std::ranges::replace(name, '_', ' ');
  return nde::printable(name);
}

}  // namespace

void SettingsWindow::ask_program(std::vector<std::string> words, std::function<void(const nde::Command::Result &)> done) {
  words.insert(words.begin(), {"env", "LC_ALL=C"});  // the words we look for are English
  asked_ = std::make_unique<nde::Command>(
      words, nullptr,
      [this, done = std::move(done)](const nde::Command::Result &result) {
        const std::unique_ptr<nde::Command> old = std::move(asked_);  // `done` may ask something else
        done(result);
        refresh();
      },
      kPatience);
}

// Changes something, and then looks at how things are now.
void SettingsWindow::tell_program(std::vector<std::string> words) {
  page_trouble_.clear();
  ask_program(std::move(words), [this](const nde::Command::Result &result) {
    if (!result.worked) {
      const std::vector<std::string> said = lines_of(result.errors);
      page_trouble_ = said.empty() ? _("The system refused to do that.")
                                   : nde::format(_("The system refused to do that: %s"), nde::printable(said.back()));
    }
    ask_for_page();
  });
}

// What a page needs to know from programs.
void SettingsWindow::ask_for_page() {
  switch (page_) {
    case Page::Power:
      if (nde::has_program("powerprofilesctl"))
        ask_program({"powerprofilesctl", "list"}, [this](const nde::Command::Result &r) { profiles_ = read_profiles(r.output); });
      break;
    case Page::DateTime:
      if (!nde::has_program("timedatectl")) break;
      ask_program({"timedatectl", "show"}, [this](const nde::Command::Result &r) {
        if (r.worked) clock_ = read_clock(r.output);
        else clock_.reset();
        if (!r.worked || !zones_.empty()) return;
        ask_program({"timedatectl", "list-timezones"}, [this](const nde::Command::Result &zones) { zones_ = lines_of(zones.output); });
      });
      break;
    case Page::Printers:
      if (nde::has_program("lpstat"))
        ask_program({"lpstat", "-p", "-d", "-o"}, [this](const nde::Command::Result &r) { printers_ = read_printers(r.output); });
      break;
    case Page::Shortcuts:
      ask_program({"nexowm", "--print-keys"}, [this](const nde::Command::Result &r) {
        if (r.worked) keys_ = read_keys(r.output);
        else keys_.reset();
      });
      break;
    default: break;
  }
}

void SettingsWindow::fill_power() {
  add_title(_("Power"));
  if (!has_settings()) return;
  Facts facts;
  for (const nde::Battery &battery : batteries_.all())
    if (battery.kind == nde::Battery::Kind::Computer) facts.emplace_back(nde::battery_name(battery), nde::battery_text(battery));
  add_facts(facts);
  if (profiles_.names.size() > 1) {
    add_heading(_("The computer should"));
    auto *profiles = new N_Segmented(left(), y_, room(), kKey);
    for (const std::string &name : profiles_.names) profiles->add(profile_label(name).c_str());
    profiles->value(static_cast<int>(std::ranges::find(profiles_.names, profiles_.now) - profiles_.names.begin()));
    profiles->on([this, profiles] {
      const auto at = static_cast<std::size_t>(profiles->value());
      if (at < profiles_.names.size()) tell_program({"powerprofilesctl", "set", profiles_.names[at]});
    });
    y_ += kKey + 2 * kGap;
  }
  add_heading(_("When nobody does anything"));
  add_minutes(_("The screen goes dark"), nde::kScreenOffAfter);
  if (nde::has_program("nexo-lock-watch")) add_minutes(_("The computer sleeps"), nde::kSleepAfter);
  else add_text(_("The computer can only sleep by itself when NexoLogin is installed."));
  add_text(_("Films keep the screen on, when their player asks for it."));
  if (!page_trouble_.empty()) add_text(page_trouble_, 2);
}

void SettingsWindow::fill_date_time() {
  add_title(_("Date and time"));
  constexpr int kClockHeight = 40;
  new Clock(left(), y_, room(), kClockHeight);
  y_ += kClockHeight + kGap;
  if (!nde::has_program("timedatectl")) return add_text(_("This system has no timedatectl, so the clock can't be set here."), 2);
  if (!clock_) return add_text(asked_ ? _("One moment…") : _("The system doesn't tell about its clock."));
  if (clock_->can_network)
    add_switch(_("Set by the network"), clock_->by_network, [this](bool on) { tell_program({"timedatectl", "set-ntp", on ? "true" : "false"}); });
  if (clock_->by_network) add_text(clock_->exact ? _("The clock is exact.") : _("No time server has answered yet."));
  else add_time_field();
  add_zone_choice();
  if (!page_trouble_.empty()) add_text(page_trouble_, 2);
}

void SettingsWindow::add_time_field() {
  constexpr int kFieldWidth = 200;
  add_heading(_("Date and time, such as 2026-12-28 15:30"));
  const auto set = [this] {
    const auto time = read_time(time_typed_.text);
    if (time) return tell_program({"timedatectl", "set-time", *time});
    page_trouble_ = _("There is no such date and time.");
    refresh();
  };
  add_field(time_typed_, kFieldWidth, set);
  add_key(_("Set"), left() + kFieldWidth + kGap)->on(set);
  y_ += kKey + kGap;
}

void SettingsWindow::add_zone_choice() {
  if (zones_.empty()) return add_text(nde::format(_("Time zone: %s"), readable(clock_->zone)));
  const auto [region, place] = split_zone(clock_->zone);
  std::set<std::string> known;
  for (const std::string &zone : zones_) known.insert(split_zone(zone).first);
  const std::vector<std::string> regions(known.begin(), known.end());
  if (!known.contains(zone_region_)) zone_region_ = region;
  std::vector<std::string> names, places, ids;
  // TRANSLATORS: time zones that belong to no part of the world, such as UTC
  for (const std::string &name : regions) names.push_back(name.empty() ? _("Others") : readable(name));
  add_heading(_("Time zone"));
  const auto at = std::ranges::find(regions, zone_region_);
  add_menu(_("Part of the world"), names, at == regions.end() ? -1 : static_cast<int>(at - regions.begin()), [this, regions](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < regions.size()) zone_region_ = regions[static_cast<std::size_t>(i)];
    refresh();
  });
  for (const std::string &zone : zones_)
    if (const auto [its_region, its_place] = split_zone(zone); its_region == zone_region_) {
      places.push_back(readable(its_place));
      ids.push_back(zone);
    }
  const auto now = std::ranges::find(ids, clock_->zone);
  add_menu(_("Place"), places, now == ids.end() ? -1 : static_cast<int>(now - ids.begin()), [this, ids](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < ids.size()) tell_program({"timedatectl", "set-timezone", ids[static_cast<std::size_t>(i)]});
  });
}

void SettingsWindow::fill_printers() {
  add_title(_("Printers"));
  if (!nde::has_program("lpstat")) return add_text(_("CUPS, which prints, isn't installed."));
  std::vector<nde::ListRow> rows;
  for (const Printer &printer : printers_.printers) {
    const char *state = printer.state == Printer::State::Printing  ? _("Prints")
                        : printer.state == Printer::State::Stopped ? _("Stopped")
                                                                   : _("Ready");
    const bool usual = printer.name == printers_.usual;
    rows.push_back({.name = nde::printable(printer.name),
                    // TRANSLATORS: %s is the state of a printer, such as "Ready"
                    .state = usual ? nde::format(_("%s, the usual one"), state) : std::string(state),
                    .icon = "printer-symbolic",
                    .lit = usual,
                    .press = [this, name = printer.name] { tell_program({"lpoptions", "-d", name}); },
                    .password = {}});
  }
  const auto add = [this](const std::vector<nde::ListRow> &list, const char *nothing) {
    const int height = nde::list_height(list);
    nde::add_list(left(), y_, room(), height, list, nothing, 0);
    y_ += height + kGap;
  };
  add_text(_("Press one to make it the usual printer."));
  add(rows, asked_ ? _("One moment…") : _("No printers"));
  if (!printers_.jobs.empty()) {
    add_heading(_("Waiting to be printed"));
    std::vector<nde::ListRow> jobs;
    for (const auto &[id, who] : printers_.jobs) {
      const auto cancel = [this, job = id] { tell_program({"cancel", job}); };
      jobs.push_back({.name = nde::printable(id), .state = nde::printable(who), .icon = "document-print-symbolic", .press = {}, .password = {},
                      .forget = cancel});
    }
    add(jobs, "");
  }
  add_key(_("Add and set up…"), left())->on([this] {
    constexpr const char *kProgram = "system-config-printer";
    if (!nde::has_program(kProgram) || nde::launch({kProgram}, "") != 0) open_link("http://localhost:631/admin");  // CUPS' own pages
  });
  add_key(_("Look again"), left() + 170 + kGap)->on([this] { ask_for_page(); });
  y_ += kKey + kGap;
  if (!page_trouble_.empty()) add_text(page_trouble_, 2);
}

}  // namespace nexo
