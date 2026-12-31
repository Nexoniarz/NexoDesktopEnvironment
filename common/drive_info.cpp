// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "drive_info.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

#include "facts.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "sizes.hpp"
#include "text.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;

constexpr int kWidth = 460, kEdge = 16, kMeter = 10;
constexpr double kNearlyFull = 0.9;

class Meter : public N_Box {
 public:
  Meter(int x, int y, int w, int h, double part) : N_Box(x, y, w, h), part_(std::clamp(part, 0.0, 1.0)) {}

 protected:
  void draw() override {
    N_Theme::fill_rounded(x(), y(), w(), h(), h() / 2.0, N_Relief::color(RELIEF_LINE));
    const int full = static_cast<int>(std::lround(w() * part_));
    if (full > 0)
      N_Theme::fill_rounded(x(), y(), std::max(full, h()), h(), h() / 2.0,
                            N_Relief::color(part_ > kNearlyFull ? RELIEF_DANGER : RELIEF_ACCENT));
  }

 private:
  double part_;
};

std::string with_part(std::uint64_t bytes, double part) {
  // TRANSLATORS: how much of a disk; it stands behind a size, as "12 GiB (34%)"
  return size_text(bytes) + " " + nde::format(_("(%d%%)"), static_cast<int>(std::lround(part * 100)));
}

Facts facts_of(const Drive &drive, const fs::space_info &space) {
  Facts facts;
  const auto add = [&facts](const char *name, const std::string &value) {
    if (!value.empty()) facts.emplace_back(name, printable(value));
  };
  add(_("Name"), drive.name);
  add(_("Model"), drive.model);
  add(_("File system"), drive.unreadable ? std::string(_("None was found")) : drive.locked ? std::string(_("Encrypted, locked")) : drive.type);
  if (drive.encrypted && !drive.locked) add(_("Encryption"), _("Yes, unlocked now"));
  add(_("Capacity"), size_text(space.capacity > 0 ? space.capacity : drive.size));
  if (space.capacity > 0) {
    const auto all = static_cast<double>(space.capacity);
    const std::uint64_t used = space.capacity - space.free;
    add(_("Used"), with_part(used, static_cast<double>(used) / all));
    add(_("Free"), with_part(space.available, static_cast<double>(space.available) / all));
  }
  add(_("Folder"), drive.place.empty() ? std::string(_("Not mounted")) : drive.place);
  add(_("Device"), drive.device);
  return facts;
}

}  // namespace

void show_drive_info(const Drives &drives, const std::string &id, const std::string &place, const char *program) {
  const std::vector<Drive> all = drives.all(true);
  const auto at = std::ranges::find_if(all, [&](const Drive &d) {
    return id.empty() ? std::ranges::find(d.places, place) != d.places.end() : d.id == id;
  });
  Drive drive = at == all.end() ? Drive{} : *at;
  if (at == all.end() && !id.empty()) return;  // it has just been taken out
  if (id.empty()) drive.place = place;  // it may be mounted at others as well
  std::error_code error;
  fs::space_info space{0, 0, 0};
  if (!drive.place.empty())
    if (const fs::space_info found = fs::space(drive.place, error); !error) space = found;

  N_Group::current(nullptr);
  auto *window = new N_Double_Window(kWidth, 100);
  window->copy_label(id.empty() ? _("File system") : printable(drive_name(drive)).c_str());
  window->xclass(program);
  window->callback([](N_Widget *w, void *) { Ntk::delete_widget(w); });
  int below = kEdge;
  if (space.capacity > 0) {
    new Meter(kEdge, below, kWidth - 2 * kEdge, kMeter, 1 - static_cast<double>(space.free) / static_cast<double>(space.capacity));
    below += kMeter + kEdge;
  }
  below += add_facts(kEdge, below, kWidth - 2 * kEdge, facts_of(drive, space)) + kEdge;
  window->end();
  fit_contents(*window, below, 0);
  window->show();
}

}  // namespace nde
