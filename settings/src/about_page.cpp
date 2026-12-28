// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The page about the desktop and the computer it runs on.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Task.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xlib.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;
constexpr const char *kDesktop = "Nexo Desktop Environment";

// Four tiles, as on the Start button, in the colours of the start screen.
class Logo : public N_Widget {
 public:
  Logo(int x, int y, int size) : N_Widget(x, y, size, size) {}

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), parent()->color());
    const int gap = w() / 12, tile = (w() - gap) / 2;
    constexpr std::array<nde::Hue, 4> kTiles{nde::Hue::Blue, nde::Hue::Green, nde::Hue::Amber, nde::Hue::Rose};
    for (int i = 0; i < 4; ++i)
      N_Theme::fill_rounded(x() + i % 2 * (tile + gap), y() + i / 2 * (tile + gap), tile, tile, tile / 4.0,
                            static_cast<N_Color>(nde::info(kTiles[static_cast<std::size_t>(i)]).rgb << 8));
  }
};

std::string toolkit_version() {
  const int version = Ntk::api_version();  // 26120200 for 26.12.02
  std::array<char, 32> text{};
  const int length = std::snprintf(text.data(), text.size(), "NTK %d.%02d.%02d", version / 1000000,
                                   version / 10000 % 100, version / 100 % 100);
  return length > 0 ? text.data() : "";
}

std::string window_system() {
  Display *display = n_x11_display();
  const char *vendor = display ? ServerVendor(display) : nullptr;
  return vendor && *vendor ? std::string("X11 (") + vendor + ")" : "X11";
}

void copy_text(const Facts &software, const Facts &hardware) {
  std::string text;
  for (const Facts &facts : {software, hardware})
    for (const auto &[name, value] : facts)
      if (!value.empty()) text += name + ": " + nde::printable(value) + "\n";
  constexpr int kClipboard = 1;
  Ntk::copy(text.data(), static_cast<int>(text.size()), kClipboard);
}

}  // namespace

Facts SettingsWindow::software() const {
  const nde::SystemInfo &system = about_->system;
  return {{_("Desktop"), std::string(kDesktop) + " " NDE_VERSION},
          {_("Toolkit"), toolkit_version()},
          {_("Window manager"), window_manager_name()},
          {_("Window system"), window_system()},
          {_("Operating system"), system.name},
          {_("Build of the system"), system.build},
          {_("Kernel"), system.kernel},
          {_("Architecture"), system.machine}};
}

Facts SettingsWindow::hardware() const {
  const nde::HardwareInfo &hardware = about_->hardware;
  std::string processor = hardware.processor;
  if (!processor.empty() && hardware.threads > 1) processor += " × " + std::to_string(hardware.threads);
  Facts facts{{_("Name of the computer"), about_->system.host},
              {_("Model"), hardware.model},
              {_("Processor"), processor},
              {_("Memory"), hardware.memory ? nde::size_text(hardware.memory) : std::string()}};
  // The same ones together.
  std::map<std::string, int> count;
  std::vector<std::string> cards;
  for (const nde::GraphicsCard &card : hardware.graphics) {
    const std::string text = card.memory ? card.name + " (" + nde::size_text(card.memory) + ")" : card.name;
    if (++count[text] == 1) cards.push_back(text);
  }
  for (const std::string &card : cards)
    facts.emplace_back(_("Graphics"), count[card] > 1 ? std::to_string(count[card]) + " × " + card : card);
  if (hardware.disk)
    facts.emplace_back(_("Disk of the system"), nde::size_text(hardware.disk) + " (" +
                                                    // TRANSLATORS: how much of a disk, such as "120 GiB free"
                                                    nde::format(_("%s free"), nde::size_text(hardware.disk_free)) + ")");
  return facts;
}

void SettingsWindow::open_link(const std::string &address) {
  load_apps();
  const nde::App *app = nde::app_for_type("x-scheme-handler/https", apps_);
  if (!app) return;
  const auto command = nde::split_command(app->exec, *app, app->file, address);
  const int error = command.empty() ? 0 : nde::launch(command, app->folder);
  if (error) std::fprintf(stderr, "nexo-settings: cannot start %s: %s\n", app->id.c_str(), std::strerror(error));
}

void SettingsWindow::fill_about() {
  if (!about_) {
    about_ = About{nde::read_system(), nde::read_hardware()};
    N_Task::run([program = program_] { return nde::ask_graphics_cards(program); },
                [this](std::vector<nde::GraphicsCard> cards) {
                  // Fewer: a card without a driver for Vulkan, which the kernel knows.
                  if (cards.empty() || cards.size() < about_->hardware.graphics.size()) return;
                  about_->hardware.graphics = std::move(cards);
                  if (page_ == Page::About) refresh();
                },
                this);
  }
  constexpr int kLogo = 72, kTitle = 38, kCopyWidth = 170;
  new Logo(left(), y_, kLogo);
  const int x = left() + kLogo + 2 * kGap, width = room() - kLogo - 2 * kGap;
  auto *title = new N_Box(x, y_ + 2, width, kTitle);
  title->label(kDesktop);
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  title->labelsize(N_Relief::type(RELIEF_TYPE_2XL).size);
  title->labelfont(NTK_HELVETICA_BOLD);
  auto *version = new N_Box(x, y_ + kTitle + 4, width, kLine);
  version->copy_label((nde::format(_("Version %s"), NDE_VERSION) + " · " + _("Made by Nexoniarz.")).c_str());
  version->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  version->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  y_ += kLogo + 2 * kGap;

  auto *tabs = new N_Segmented(left(), y_, std::min(room() - kCopyWidth - kGap, 420), kKey);
  for (const char *name : {_("System"), _("Credits"), _("License")}) tabs->add(name);
  tabs->value(about_tab_);
  tabs->on([this, tabs] {
    about_tab_ = tabs->value();
    refresh();
  });
  if (about_tab_ == 0) {
    N_Button *copy = add_key(_("Copy details"), left() + room() - kCopyWidth);
    copy->on([this, copy] {
      copy_text(software(), hardware());
      copy->copy_label(_("Copied"));
    });
  }
  y_ += kKey + 2 * kGap;
  if (about_tab_ == 1) return add_credits();
  if (about_tab_ == 2) return add_license();
  add_system();
}

void SettingsWindow::add_system() {
  constexpr int kIcon = 48, kLinkWidth = 170;
  const nde::SystemInfo &system = about_->system;
  N_Image *icon = system.logo.empty() ? nullptr : nde::find_icon(system.logo, kIcon);
  const int indent = icon ? kIcon + kGap : 0;
  if (icon) (new N_Box(left(), y_, kIcon, kIcon))->image(icon);
  auto *name = new N_Box(left() + indent, y_, room() - indent - kLinkWidth - kGap, kIcon);
  name->copy_label(nde::printable(system.name).c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  name->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size + 5);
  name->labelfont(NTK_HELVETICA_BOLD);
  if (system.home.starts_with("https://")) {
    auto *link = new N_Button(left() + room() - kLinkWidth, y_ + (kIcon - kKey) / 2, kLinkWidth, kKey);
    link->copy_label(_("Website"));
    link->copy_tooltip(nde::printable(system.home).c_str());
    link->on([this, home = system.home] { open_link(home); });
  }
  y_ += kIcon + kGap;

  add_heading(_("Hardware"));
  add_facts(hardware());
  add_heading(_("Software"));
  add_facts(software());
}

void SettingsWindow::add_credits() {
  add_heading(_("Author"));
  add_facts({{"Nexoniarz", _("The desktop, NexoWM and NTK")}});
  add_heading(_("Built with"));
  add_facts({{"NTK", _("The toolkit, based on the work of the FLTK project")},
             {"ReliefUI", _("The look")},
             {"libxcb, Xlib", _("Talking to the X server")},
             {"D-Bus", _("Talking to other programs")},
             {"PulseAudio", _("Sound")},
             {"curl, JSON for Modern C++", _("Weather")},
             {"GNU gettext", _("Translations")}});
  add_heading(_("Data"));
  add_facts({{"Open-Meteo.com", _("Forecasts (CC BY 4.0)")},
             {"OpenStreetMap", _("Places (ODbL), through Photon")}});
}

void SettingsWindow::add_license() {
  add_text(_("Copyright 2026 Nexoniarz. The desktop is free software under the Apache License, Version 2.0."), 2);
  add_text(_("You may use, change and share it, also for money, as long as the license and the notices stay with it. "
             "It comes without any warranty."), 2);
  add_text(_("The parts that others made have their own licenses."));
  add_key(_("Read the license"), left())->on([this] { open_link("https://www.apache.org/licenses/LICENSE-2.0"); });
  y_ += kKey + kGap;
}

}  // namespace nexo
