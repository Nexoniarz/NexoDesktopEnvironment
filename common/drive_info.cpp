// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "drive_info.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <limits>
#include <system_error>
#include <utility>

#include "apps.hpp"
#include "facts.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "run_app.hpp"
#include "sizes.hpp"
#include "text.hpp"

namespace nde {

namespace {

namespace fs = std::filesystem;

constexpr int kWidth = 520, kEdge = 20, kGap = 12, kHead = 72, kPicture = 56, kHeading = 32, kKey = 36;
constexpr double kNearlyFull = 0.9;

// The picture of the disk, its name, and in one line what it is.
class Head : public N_Widget {
 public:
  Head(int x, int y, int w, const char *icon, std::string name, std::string kind)
      : N_Widget(x, y, w, kHead), icon_(icon), name_(std::move(name)), kind_(std::move(kind)) {
    copy_label(name_.c_str());  // what screen readers say
    labeltype(NTK_NO_LABEL);
  }

 protected:
  void draw() override {
    constexpr int kNameLine = 30, kKindLine = 22;
    n_rectf(x(), y(), w(), h(), parent()->color());
    if (N_Image *picture = find_icon(icon_, kPicture)) picture->draw(x(), y() + (h() - kPicture) / 2);
    const int left = x() + kPicture + kGap + 4, room = x() + w() - left, top = y() + (h() - kNameLine - kKindLine) / 2;
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_XL).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(shortened(name_, room).c_str(), left, top, room, kNameLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    n_draw(shortened(kind_, room).c_str(), left, top + kNameLine, room, kKindLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
  }

 private:
  const char *icon_;
  const std::string name_, kind_;
};

// How full it is: a ring with the part in it, and the sizes beside it.
class Usage : public N_Widget {
 public:
  static constexpr int kHeight = 152;
  Usage(int x, int y, int w, const fs::space_info &space)
      : N_Widget(x, y, w, kHeight), space_(space),
        part_(std::clamp(1 - static_cast<double>(space.free) / static_cast<double>(space.capacity), 0.0, 1.0)) {}

 protected:
  void draw() override {
    constexpr int kRing = 112, kThick = 14, kPad = 20, kRow = 32, kDot = 10;
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), N_Relief::color(RELIEF_KEY));
    const double radius = (kRing - kThick) / 2.0, middle_x = x() + kPad + kRing / 2.0, middle_y = y() + h() / 2.0;
    const N_Color used = N_Relief::color(part_ > kNearlyFull ? RELIEF_DANGER : RELIEF_ACCENT), rest = n_color_average(N_Relief::color(RELIEF_TEXT_SECONDARY), N_Relief::color(RELIEF_KEY), 0.35F);
    const auto ring = [&](double from, double to, N_Color colour) {
      n_color(colour);
      n_begin_line();
      n_arc(middle_x, middle_y, radius, from, to);
      n_end_line();
    };
    constexpr double kTop = 90, kRound = 360;  // degrees, against the clock
    n_line_style(NTK_SOLID | NTK_CAP_FLAT, kThick);
    ring(0, kRound, rest);
    n_line_style(NTK_SOLID | NTK_CAP_ROUND, kThick);
    if (part_ > 0) ring(kTop, kTop - kRound * part_, used);
    n_line_style(0);

    const int inside = kRing - 2 * kThick, left = static_cast<int>(middle_x) - inside / 2, half = 26;
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(RELIEF_TYPE_2XL).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(percent(part_).c_str(), left, static_cast<int>(middle_y) - half + 4, inside, half, NTK_ALIGN_CENTER, nullptr, 0);
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    n_draw(shortened(_("used"), inside).c_str(), left, static_cast<int>(middle_y) + 4, inside, half - 8, NTK_ALIGN_CENTER, nullptr, 0);

    struct Line {
      std::string name, value;
      N_Color dot;
      bool has_dot, strong;
    };
    const std::array<Line, 3> lines{{{_("Used"), size_text(space_.capacity - space_.free), used, true, false},
                                     {_("Free"), size_text(space_.available), rest, true, false},
                                     {_("Capacity"), size_text(space_.capacity), rest, false, true}}};
    const int at = x() + 2 * kPad + kRing, right = x() + w() - kPad, room = (right - at) / 2;
    int top = y() + (h() - static_cast<int>(lines.size()) * kRow) / 2;
    for (const Line &line : lines) {
      if (line.has_dot) N_Theme::fill_rounded(at, top + (kRow - kDot) / 2.0, kDot, kDot, kDot / 2.0, line.dot);
      else {
        n_color(N_Relief::color(RELIEF_LINE));
        n_xyline(at, top, right);
      }
      const int words = at + (line.has_dot ? kDot + kGap : 0);
      n_font(line.strong ? NTK_HELVETICA_BOLD : NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
      n_color(N_Relief::color(line.strong ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
      n_draw(shortened(line.name, room).c_str(), words, top, room, kRow, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
      n_color(N_Relief::color(RELIEF_TEXT));
      n_draw(line.value.c_str(), right - room, top, room, kRow, NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE, nullptr, 0);
      top += kRow;
    }
  }

 private:
  // TRANSLATORS: a part of a whole, as "34%"
  static std::string percent(double part) { return nde::format(_("%d%%"), static_cast<int>(std::lround(part * 100))); }

  const fs::space_info space_;
  const double part_;
};

struct About {
  const char *icon = "drive-harddisk";
  std::string kind;  // in one line
  Facts files, hardware;
};

std::string bus_text(const std::string &bus) {
  if (bus == "usb") return "USB";
  if (bus == "nvme") return "NVMe";
  if (bus == "ata") return "SATA";
  if (bus == "sdio") return _("memory card");
  if (bus == "ieee1394") return "FireWire";
  return {};
}

std::string kind_of(const Drive &drive, const DriveDetails &more) {
  if (drive.folder) return drive.encrypted ? _("Encrypted folder") : drive.far ? _("Folder of another computer") : _("Mounted folder");
  if (more.turns) return *more.turns ? _("Hard disk") : _("Solid state disk");
  return drive.removable ? _("Removable disk") : _("Disk");
}

std::string options_text(const std::string &place) {
  const std::vector<Mount> all = read_mounts();
  const auto at = std::find_if(all.rbegin(), all.rend(), [&place](const Mount &m) { return m.place == place; });
  std::string out;
  if (at == all.rend()) return out;
  for (const std::string &option : at->options) out += (out.empty() ? "" : ", ") + option;
  return out;
}

About about(const Drive &drive, const DriveDetails &more, const fs::space_info &space) {
  About out;
  if (drive.folder) out.icon = drive.encrypted ? "folder-locked" : "folder-remote";
  else if (drive.removable) out.icon = "drive-removable-media";
  if (!find_icon(out.icon, kPicture)) out.icon = drive.folder ? "folder" : "drive-harddisk";
  for (const std::string &word : {kind_of(drive, more), bus_text(more.bus), drive.model}) out.kind += (out.kind.empty() || word.empty() ? "" : " · ") + printable(word);

  const auto yes_no = [](bool yes) { return std::string(yes ? _("Yes") : _("No")); };
  Facts &files = out.files;
  files.emplace_back(_("File system"), drive.unreadable ? std::string(_("None was found")) : drive.locked ? std::string(_("Encrypted, locked")) : drive.type);
  files.emplace_back(_("Folder"), drive.place.empty() ? std::string(_("Not mounted")) : drive.place);
  if (drive.folder) files.emplace_back(drive.encrypted ? _("Encrypted files") : _("Source"), drive.device);
  else files.emplace_back(_("Device"), drive.device);
  if (space.capacity == 0 && drive.size > 0) files.emplace_back(_("Capacity"), size_text(drive.size));
  if (drive.encrypted && !drive.locked)
    files.emplace_back(_("Encryption"), more.encryption.empty() ? std::string(_("Yes, unlocked now")) : nde::format(_("%s, unlocked now"), more.encryption));
  files.emplace_back("UUID", more.uuid);
  if (more.partition > 0) {
    const std::string table = more.table == "dos" ? "MBR" : more.table == "gpt" ? "GPT" : more.table;
    files.emplace_back(_("Partition"), std::to_string(more.partition) + (table.empty() ? "" : " (" + table + ")"));
  }
  if (more.read_only) files.emplace_back(_("Read only"), yes_no(true));
  files.emplace_back(_("Mounted with"), drive.place.empty() ? std::string() : options_text(drive.place));

  Facts &hardware = out.hardware;
  hardware.emplace_back(_("Manufacturer"), more.vendor);
  hardware.emplace_back(_("Model"), more.model);
  hardware.emplace_back(_("Serial number"), more.serial);
  hardware.emplace_back(_("Firmware"), more.revision);
  hardware.emplace_back(_("Size of the whole disk"), more.size > 0 ? size_text(more.size) : std::string());
  if (more.rounds > 0) hardware.emplace_back(_("Speed"), nde::format(_("%d rotations per minute"), more.rounds));
  if (more.healthy) hardware.emplace_back(_("Health"), *more.healthy ? _("Good") : _("Failing: save what is on it"));
  if (more.celsius) hardware.emplace_back(_("Temperature"), std::to_string(*more.celsius) + " °C");
  if (more.hours) {
    const auto hours = static_cast<int>(std::min<std::int64_t>(*more.hours, std::numeric_limits<int>::max()));
    hardware.emplace_back(_("In use for"), nde::format(ngettext("%d hour", "%d hours", static_cast<unsigned long>(hours)), hours));
  }
  return out;
}

std::string text_of(const std::string &name, const About &what, const fs::space_info &space) {
  std::string out = name + "\n" + what.kind + "\n";
  const auto add = [&out](const std::string &key, const std::string &value) {
    if (!value.empty()) out += key + ": " + printable(value) + "\n";
  };
  if (space.capacity > 0) {
    add(_("Capacity"), size_text(space.capacity));
    add(_("Used"), size_text(space.capacity - space.free));
    add(_("Free"), size_text(space.available));
  }
  for (const Facts *facts : {&what.files, &what.hardware})
    for (const auto &[key, value] : *facts) add(key, value);
  return out;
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
  if (drive.type.empty() && !drive.place.empty())  // without UDisks
    for (const Mount &mount : read_mounts())
      if (mount.place == drive.place) {
        drive.type = short_type(mount.type);
        drive.device = mount.source;
      }
  std::error_code error;
  fs::space_info space{0, 0, 0};
  if (!drive.place.empty() && !drive.far)
    if (const fs::space_info found = fs::space(drive.place, error); !error) space = found;
  const About what = about(drive, drives.details(drive.id), space);
  const std::string name = id.empty() ? std::string(_("File system")) : printable(drive_name(drive));

  N_Group::current(nullptr);
  auto *window = new N_Double_Window(kWidth, 100);
  window->copy_label(name.c_str());
  window->xclass(program);
  window->callback([](N_Widget *w, void *) { Ntk::delete_widget(w); });
  constexpr int kInside = kWidth - 2 * kEdge;
  int below = kEdge - 8;
  new Head(kEdge, below, kInside, what.icon, name, what.kind);
  below += kHead + 8;
  if (space.capacity > 0) {
    new Usage(kEdge, below, kInside, space);
    below += Usage::kHeight + 4;
  }
  const auto section = [&below](const char *title, const Facts &facts) {
    if (std::ranges::all_of(facts, [](const auto &fact) { return fact.second.empty(); })) return;
    auto *heading = new N_Box(kEdge + 4, below, kInside - 4, kHeading);
    heading->copy_label(title);
    heading->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
    heading->labelfont(NTK_HELVETICA_BOLD);
    below += kHeading;
    below += add_facts(kEdge, below, kInside, facts) + 4;
  };
  section(_("Files"), what.files);
  section(_("Hardware"), what.hardware);
  const int above = 8, foot = above + kKey + kEdge, width = (kInside - kGap) / 2;
  below += above;
  auto *copy = new N_Button(kEdge, below, width, kKey);
  copy->copy_label(_("Copy all of this"));
  copy->on([text = text_of(name, what, space)] { Ntk::copy(text.data(), static_cast<int>(text.size()), 1); });
  auto *open = new N_Button(kEdge + kGap + width, below, width, kKey);
  open->copy_label(_("Open the folder"));
  N_Relief::style(open, RELIEF_STYLE_PRIMARY);
  if (drive.place.empty()) open->deactivate();
  open->on([place = drive.place] {
    Apps apps;
    apps.load(data_folders(), AppContext::from_environment());
    open_file(apps, place, "inode/directory");
  });
  window->end();
  fit_contents(*window, below - above + foot, foot);
  window->show();
}

}  // namespace nde
