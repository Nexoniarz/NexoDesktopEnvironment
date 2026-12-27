// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "other_toolkits.hpp"

#include <NTK/N_Relief.H>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

#include "gtk_theme.hpp"
#include "lines.hpp"
#include "settings_client.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr const char *kAdwaitaMark = "/* Written by nexo-settingsd; it goes when the session ends. */";

OtherToolkits *in_use = nullptr;

// When the X server goes, Xlib ends the program without coming back to main().
void leave_at_exit() {
  if (in_use) in_use->leave();
}

void complain(const char *what) { std::fprintf(stderr, "nexo-settingsd: cannot write %s\n", what); }

}  // namespace

OtherToolkits::OtherToolkits(const Store &store)
    : store_(store), config_(config_file("").parent_path().parent_path()),
      borrowed_(config_, config_file("borrowed-lines")),
      bus_(DBUS_BUS_SESSION, [](DBusMessage *) { return false; }) {
  if (const char *home = std::getenv("HOME")) home_ = home;
  static const bool registered = std::atexit(leave_at_exit) == 0;
  if (!registered) std::fputs("nexo-settingsd: cannot prepare for a sudden end\n", stderr);
  in_use = this;
}

OtherToolkits::~OtherToolkits() {
  leave();
  in_use = nullptr;
}

void OtherToolkits::leave() {
  show_adwaita(false);
  if (!borrowed_.give_back()) complain("the settings of Qt programs back");
}

void OtherToolkits::show() {
  show_gtk();
  show_qt();
}

void OtherToolkits::show_gtk() {
  const std::string wanted = store_.text(kGtkTheme), icons = store_.text(kIconTheme);
  std::map<std::string, std::string> values;
  const bool ours = wanted.empty();
  if (ours && home_.is_absolute()) {
    const std::string name = gtk_theme_name(store_.text(kTheme), store_.text(kAccent), store_.text(kCorners));
    // Not in XDG_DATA_HOME, where GTK 2 doesn't look.
    if (write_gtk_theme(home_ / ".themes", name)) values["Net/ThemeName"] = name;
    else complain("a theme for GTK");
  } else if (!ours && wanted != kLeaveAlone) {
    values["Net/ThemeName"] = wanted;
  }
  if (!icons.empty()) values["Net/IconThemeName"] = icons;
  xsettings_.set(values);
  show_adwaita(ours);
}

void OtherToolkits::show_adwaita(bool on) {
  const fs::path file = config_ / "gtk-4.0" / "gtk.css";
  std::error_code error;
  if (fs::exists(fs::symlink_status(file, error))) {
    std::string first;
    std::ifstream in(file);
    std::getline(in, first);
    if (first != kAdwaitaMark) return;  // the user's own
  }
  if (!on) fs::remove(file, error);
  else if (!write_file(file, kAdwaitaMark + ("\n" + adwaita_colours()))) complain("the colours for libadwaita");
}

void OtherToolkits::show_qt() {
  std::vector<Borrowed::Line> lines;
  const std::string icons = store_.text(kIconTheme);
  const fs::path folder = config_file("");
  if (store_.on(kQtColours)) {
    const std::string name = "NDE-" + store_.text(kTheme) + "-" + store_.text(kAccent);
    // The name changes with the look, which qt5ct and qt6ct notice.
    const fs::path palette = folder / ("qt-" + name + ".conf");
    if (write_file(palette, N_Relief::export_theme(RELIEF_EXPORT_QTCT))) {
      std::error_code error;
      std::vector<fs::path> old;
      for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error))
        if (it->path() != palette && it->path().filename().string().starts_with("qt-NDE-")) old.push_back(it->path());
      for (const fs::path &file : old) fs::remove(file, error);
      for (const char *file : {"qt5ct/qt5ct.conf", "qt6ct/qt6ct.conf"}) {
        lines.push_back({file, "Appearance", "color_scheme_path", palette.string()});
        lines.push_back({file, "Appearance", "custom_palette", "true"});
      }
    } else {
      complain("the colours for Qt");
    }
    each_ini_line(N_Relief::export_theme(RELIEF_EXPORT_KDE), [&](const std::string &in, const std::string &key, const std::string &value) {
      if (in.starts_with("Colors:")) lines.push_back({"kdeglobals", in, key, value});
      if (in == "Colors:Header") lines.push_back({"kdeglobals", "Colors:Header][Inactive", key, value});
      if (in == "WM") lines.push_back({"kdeglobals", in, key, value});
    });
    lines.push_back({"kdeglobals", "General", "ColorScheme", name});
  }
  if (!icons.empty()) {
    for (const char *file : {"qt5ct/qt5ct.conf", "qt6ct/qt6ct.conf"}) lines.push_back({file, "Appearance", "icon_theme", icons});
    lines.push_back({"kdeglobals", "Icons", "Theme", icons});
  }
  if (!borrowed_.hold(lines)) complain("the settings of Qt programs");
  tell_kde();
}

// KDE's programs read their colours again when they hear this.
void OtherToolkits::tell_kde() {
  constexpr dbus_int32_t kPaletteChanged = 0, kNothing = 0;
  Message palette(dbus_message_new_signal("/KGlobalSettings", "org.kde.KGlobalSettings", "notifyChange"));
  if (palette && dbus_message_append_args(palette.get(), DBUS_TYPE_INT32, &kPaletteChanged, DBUS_TYPE_INT32, &kNothing, DBUS_TYPE_INVALID))
    bus_.send(std::move(palette));
  Message icons(dbus_message_new_signal("/KIconLoader", "org.kde.KIconLoader", "iconChanged"));
  if (icons && dbus_message_append_args(icons.get(), DBUS_TYPE_INT32, &kNothing, DBUS_TYPE_INVALID)) bus_.send(std::move(icons));
}

}  // namespace nde
