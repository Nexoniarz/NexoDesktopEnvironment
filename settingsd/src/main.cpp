// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <algorithm>
#include <array>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "colours.hpp"
#include "displays.hpp"
#include "headphone_battery.hpp"
#include "i18n.hpp"
#include "input.hpp"
#include "lines.hpp"
#include "look.hpp"
#include "other_toolkits.hpp"
#include "quit_signals.hpp"
#include "session_part.hpp"
#include "screen_colours.hpp"
#include "screen_power.hpp"
#include "service.hpp"
#include "settings_client.hpp"
#include "wallpaper_list.hpp"

namespace {
bool running = true;
}

namespace {

// What window frames need of the style in use, for nexowm: " plane=RRGGBB line=RRGGBB ..."
std::string title_bar_colours() {
  constexpr std::array<std::pair<const char *, Relief_Role>, 13> kParts{
      {{"plane", RELIEF_PLANE}, {"line", RELIEF_LINE}, {"hover", RELIEF_HOVER}, {"key", RELIEF_KEY_HOVER},
       {"key-edge", RELIEF_KEY_EDGE}, {"key-lip", RELIEF_KEY_LIP}, {"key-highlight", RELIEF_KEY_HIGHLIGHT}, {"text", RELIEF_TEXT}, {"text-muted", RELIEF_TEXT_MUTED},
       {"led-off", RELIEF_LED_OFF}, {"accent", RELIEF_ACCENT}, {"on-accent", RELIEF_ON_ACCENT}, {"danger", RELIEF_DANGER}}};
  std::string out;
  for (const auto &[name, role] : kParts) {
    std::array<char, sizeof "RRGGBB"> digits{};
    // NTK has a colour's index in the lowest byte.
    std::snprintf(digits.data(), digits.size(), "%06X", static_cast<unsigned>(N_Relief::rgb(role)) >> 8 & 0xFFFFFFU);
    out += std::string(" ") + name + "=" + digits.data();
  }
  return out;
}

// " font=Segoe+UI,Selawik": words end with a space. Empty for the usual one.
std::string title_font() {
  const char *family = N_Theme::current().font();
  if (!family) return {};
  std::string out = " font=";
  for (const char *c = family; *c; ++c) {
    if (*c == ',' || *c == '+') out += *c == ',' ? "," : "";
    else if (*c != ' ') out += *c;
    else if (out.back() != ',' && out.back() != '=') out += '+';
  }
  return out;
}

// And the shape of the style: " window-radius=8 key-radius=4 key-drawing=flat"
std::string title_bar_shape() {
  constexpr int kMostWindow = 16, kMostKey = 12;  // more would cut into a title bar; a pill is 10000
  const N_Part_Style &key = N_Theme::current().style(N_PART_KEY);
  const int radius = key.radius >= 0 ? key.radius : N_Relief::radius(RELIEF_RADIUS_KEY);
  const char *drawing = key.drawing == N_Part_Style::FLAT ? "flat" : key.drawing == N_Part_Style::BEVEL ? "bevel" : "relief";
  return " window-radius=" + std::to_string(std::clamp(N_Relief::radius(RELIEF_RADIUS_PLANE), 0, kMostWindow)) +
         " key-radius=" + std::to_string(std::clamp(radius, 0, kMostKey)) + " key-drawing=" + drawing + title_font();
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");

  constexpr int kUsageError = 2;
  if (argc > 1) {
    const std::string_view arg = argv[1];
    if (arg == "--version") {
      std::printf("nexo-settingsd %s\n", NDE_VERSION);
      return 0;
    }
    if (arg == "--help") {
      std::fputs(_("Usage: nexo-settingsd [OPTION]\n"
                   "Keeps the settings of the Nexo Desktop Environment and puts them into effect.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    }
    std::fprintf(stderr, _("nexo-settingsd: unknown option \"%s\"\n"), argv[1]);
    return kUsageError;
  }

  // Its look comes from here. Asking the portal would be asking ourselves, before we can answer.
  setenv("NTK_RELIEF_FOLLOW_SYSTEM", "0", 1);
  n_open_display();
  if (!nde::on_quit_signals([] { running = false; })) {
    std::fputs("nexo-settingsd: cannot set up signals\n", stderr);
    return 1;
  }
  nde::be_a_part_of_the_session("nexo-settingsd");
  try {
    nde::Store store(nde::config_file("settings.conf"));
    store.load();
    const nde::Displays displays;
    const auto place_displays = [&] {
      const std::string wanted = store.text(nde::kDisplays);
      if (wanted.empty()) return;
      std::vector<nde::Display> all = displays.read();
      // With other monitors than those it is about, the server's choice is better.
      if (nde::read_displays(wanted, all) && !displays.apply(all))
        std::fputs("nexo-settingsd: the X server refuses these displays\n", stderr);
    };
    nde::ScreenColours light;
    if (!light.ok()) std::fputs("nexo-settingsd: no RandR 1.3, so no night light or colour profiles\n", stderr);
    const auto shine = [&] {
      light.show({.warm = store.on(nde::kNightLight), .kelvin = store.number(nde::kNightLightTemperature),
                  .profiles = nde::read_monitor_files(store.text(nde::kColourProfiles))});
    };
    const auto our_look = [&] {
      return nde::Look{.theme = store.text(nde::kTheme), .accent = store.text(nde::kAccent),
                       .corners = nde::corners_for(store.text(nde::kStyle), store.text(nde::kCorners), store.text(nde::kStyleCorners)), .style = store.text(nde::kStyle),
                       .font = store.text(nde::kFont), .fixed_font = store.text(nde::kFixedFont), .clear_text = store.on(nde::kClearText)};
    };
    // The window manager reads it from the root window. It has the colours of our own style itself.
    std::string told;
    const auto tell_look = [&] {
      const std::string accent = store.text(nde::kAccent);
      const bool own_accent = nde::read_rgb(accent).has_value();
      std::string look = store.text(nde::kTheme) + (own_accent ? "" : " " + accent) + " " + store.text(nde::kCorners);
      const bool own_letters = !store.text(nde::kFont).empty() || store.on(nde::kClearText);
      if (store.text(nde::kStyle) != nde::kOwnStyle || own_letters) look += title_bar_colours() + title_bar_shape();
      else if (own_accent) look += title_bar_colours();
      if (look == told) return;
      told = look;
      XChangeProperty(n_display, RootWindow(n_display, n_screen),
                      XInternAtom(n_display, "_NEXO_THEME", False), XInternAtom(n_display, "UTF8_STRING", False),
                      8, PropModeReplace, reinterpret_cast<const unsigned char *>(look.data()),
                      static_cast<int>(look.size()));
      XFlush(n_display);
    };
    std::unique_ptr<nde::Input> input;
    std::unique_ptr<nde::ScreenPower> power;
    std::unique_ptr<nde::OtherToolkits> others;
    // Our own look, which the themes for others are made of.
    const auto look_so = [&] {
      nde::use_look(our_look());
      tell_look();
      if (others) others->show();
    };
    const nde::Service service(
        store,
        [&](const std::string &name) {
          if (name == nde::kNightLight || name == nde::kNightLightTemperature || name == nde::kColourProfiles) shine();
          else if (name == nde::kDisplays) {
            place_displays();
            if (others) others->show();  // the scale
          }
          else if (name == nde::kScreenOffAfter) { if (power) power->set(store.number(nde::kScreenOffAfter)); }
          else if (name == nde::kTheme || name == nde::kAccent || name == nde::kCorners || name == nde::kStyleCorners || name == nde::kStyle ||
                   name == nde::kFont || name == nde::kFixedFont || name == nde::kClearText ||
                   name == nde::kIconTheme || name == nde::kGtkTheme || name == nde::kQtColours || name == nde::kCursorTheme ||
                   name == nde::kCursorSize) look_so();
          else if (input) input->changed(name);
        },
        [] { running = false; });
    place_displays();
    input = std::make_unique<nde::Input>(store);
    power = std::make_unique<nde::ScreenPower>();
    power->set(store.number(nde::kScreenOffAfter));
    others = std::make_unique<nde::OtherToolkits>(store);
    look_so();
    std::unique_ptr<nde::HeadphoneBattery> headphones;
    try {
      headphones = std::make_unique<nde::HeadphoneBattery>();
    } catch (const std::runtime_error &) {
      // Without a system bus there is no Bluetooth either.
    }
    shine();  // not before the bus says that we are the only one
    constexpr double kForever = 1e20;
    while (running) Ntk::wait(kForever);
  } catch (const std::exception &error) {
    std::fprintf(stderr, "nexo-settingsd: %s\n", error.what());
    return 1;
  }
  return 0;
}
