// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "other_toolkits.hpp"

#include <NTK/N_Relief.H>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "colour_schemes.hpp"
#include "apps.hpp"
#include "gtk_theme.hpp"
#include "lines.hpp"
#include "resources.hpp"
#include "settings_client.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr int kFontPoints = 10;  // the size that GTK and KDE have when nobody chose one
constexpr int kWhole = 100;  // percent
constexpr const char *kSchemeStart = "NDE-", *kSchemeEnd = ".colors";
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
  if (home_.is_absolute()) schemes_ = data_folders().front() / "color-schemes";
  static const bool registered = std::atexit(leave_at_exit) == 0;
  if (!registered) std::fputs("nexo-settingsd: cannot prepare for a sudden end\n", stderr);
  in_use = this;
}

OtherToolkits::~OtherToolkits() {
  leave();
  in_use = nullptr;
}

void OtherToolkits::leave() {
  show_colours(false);
  if (!borrowed_.give_back()) complain("the settings of Qt programs back");
  if (!write_kde_scheme("")) complain("the colours for KDE");
}

void OtherToolkits::show() {
  scale_ = scale_of_resources(read_resources());
  cursors_.set(store_.text(kCursorTheme), store_.number(kCursorSize) * static_cast<std::uint32_t>(scale_) / kWhole);
  show_gtk();
  show_qt();
}

void OtherToolkits::show_gtk() {
  const std::string wanted = store_.text(kGtkTheme), icons = store_.text(kIconTheme);
  const std::string cursors = store_.text(kCursorTheme);
  XSettingsValues values;
  const bool ours = wanted.empty();
  if (ours && home_.is_absolute()) {
    const std::string style = store_.text(kStyle), corners = corners_for(style, store_.text(kCorners), store_.text(kStyleCorners));
    const bool own = style == kOwnStyle;
    const std::string clear = store_.on(kClearText) ? "-clear" : "";  // programs read it again only by another name
    const std::string name = gtk_theme_name(store_.text(kTheme), store_.text(kAccent), (own ? corners : corners.empty() ? style : style + "-" + corners) + clear);
    // Not in XDG_DATA_HOME, where GTK 2 doesn't look.
    if (write_gtk_theme(home_ / ".themes", name)) values["Net/ThemeName"] = name;
    else complain("a theme for GTK");
  } else if (!ours && wanted != kLeaveAlone) {
    values["Net/ThemeName"] = wanted;
  }
  if (ours) {
    // As our own windows have it: the program's icon at the left, and dialogs in frames of the window manager.
    values["Gtk/DecorationLayout"] = "icon:minimize,maximize,close";
    values["Gtk/DialogsUseHeader"] = 0;
    values["Gtk/MenuImages"] = 1;
    values["Gtk/ButtonImages"] = 1;
  }
  // The user's choice, not a style's, which most of them don't have; in the size that GTK starts with.
  if (const std::string font = store_.text(kFont); !font.empty()) values["Gtk/FontName"] = font + " " + std::to_string(kFontPoints);
  if (!icons.empty()) values["Net/IconThemeName"] = icons;
  if (!cursors.empty()) values["Gtk/CursorThemeName"] = cursors;
  // GTK makes windows larger by whole numbers only; the rest goes to its text.
  const int whole = std::max(scale_ / kWhole, 1);
  if (scale_ != kWhole || told_scale_) {
    told_scale_ = true;
    constexpr int kDots = 96 * 1024;  // an inch, in 1024ths
    values["Gdk/WindowScalingFactor"] = whole;
    values["Gdk/UnscaledDPI"] = kDots * scale_ / kWhole / whole;
    values["Xft/DPI"] = kDots * scale_ / kWhole;
  }
  if (const std::uint32_t size = store_.number(kCursorSize); size != 0)
    values["Gtk/CursorThemeSize"] = static_cast<std::int32_t>(size) * scale_ / kWhole / whole;
  xsettings_.set(values);
  show_colours(ours);
}

void OtherToolkits::show_colours(bool on) {
  // Libadwaita knows no themes, only this file. GTK 3 needs it just when the
  // user's own file has colours, as those win over the ones of any theme.
  for (const char *folder : {"gtk-4.0", "gtk-3.0"}) {
    const fs::path file = config_ / folder / "gtk.css";
    std::error_code error;
    const fs::file_status status = fs::symlink_status(file, error);
    if (fs::exists(status)) {
      if (!fs::is_regular_file(status)) continue;  // a link, perhaps to a read-only store
      std::ifstream in(file, std::ios::binary);
      const std::string text{std::istreambuf_iterator<char>(in), {}};
      if (!in) {
        complain("the colours for GTK");
        continue;
      }
      if (!text.starts_with(kAdwaitaMark)) {  // the user's own
        const std::string wanted = with_own_part(text, on ? gtk_colours() : std::string());
        if (wanted != text && !write_file(file, wanted)) complain("the colours for GTK");
        continue;
      }
    } else if (std::string_view(folder) == "gtk-3.0") {
      continue;
    }
    if (!on) fs::remove(file, error);
    else if (!write_file(file, kAdwaitaMark + ("\n" + gtk_colours()))) complain("the colours for GTK");
  }
}

// A file with all of the colours. Away from Plasma, KDE's programs take the
// ones in kdeglobals no longer, only a scheme that they find by its name.
bool OtherToolkits::write_kde_scheme(const std::string &name) {
  if (schemes_.empty()) return name.empty();
  const fs::path file = schemes_ / (name + kSchemeEnd);
  bool ok = true;
  if (!name.empty()) {
    std::string text = N_Relief::export_theme(RELIEF_EXPORT_KDE);
    for (const char *key : {"ColorScheme", "Name"}) text = with_ini_value(text, "General", key, name);
    ok = write_file(file, text);
  }
  std::error_code error;
  std::vector<fs::path> old;
  for (fs::directory_iterator it(schemes_, error); !error && it != fs::directory_iterator(); it.increment(error)) {
    const std::string found = it->path().filename().string();
    if ((name.empty() || it->path() != file) && found.starts_with(kSchemeStart) && found.ends_with(kSchemeEnd)) old.push_back(it->path());
  }
  for (const fs::path &one : old) fs::remove(one, error);
  return ok;
}

// The files of programs whose own choice of colours would win.
std::vector<std::string> OtherToolkits::with_own_scheme() const {
  constexpr std::uintmax_t kMost = 1 << 20;  // bytes; settings are far smaller
  std::vector<std::string> out;
  std::error_code error;
  for (fs::directory_iterator it(config_, error); !error && it != fs::directory_iterator(); it.increment(error)) {
    std::error_code gone;
    const std::string name = it->path().filename().string();
    if (!name.ends_with("rc") || !fs::is_regular_file(it->symlink_status(gone)) || it->file_size(gone) > kMost || gone) continue;
    std::ifstream in(it->path(), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    if (ini_value(text, "UiSettings", "ColorScheme")) out.push_back(name);
  }
  return out;
}

void OtherToolkits::show_qt() {
  std::vector<Borrowed::Line> lines;
  const std::string icons = store_.text(kIconTheme);
  const fs::path folder = config_file("");
  if (store_.on(kQtColours)) {
    std::string accent = store_.text(kAccent);
    std::erase(accent, '#');
    const std::string name = "NDE-" + store_.text(kTheme) + "-" + accent +
                             (store_.text(kStyle) == kOwnStyle ? "" : "-" + store_.text(kStyle)) + (store_.on(kClearText) ? "-clear" : "");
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
    if (write_kde_scheme(name)) {
      lines.push_back({"kdeglobals", "UiSettings", "ColorScheme", name});
      for (const std::string &file : with_own_scheme()) lines.push_back({file, "UiSettings", "ColorScheme", name});
    } else {
      complain("the colours for KDE");
    }
  }
  if (!icons.empty()) {
    for (const char *file : {"qt5ct/qt5ct.conf", "qt6ct/qt6ct.conf"}) lines.push_back({file, "Appearance", "icon_theme", icons});
    lines.push_back({"kdeglobals", "Icons", "Theme", icons});
  }
  // As QFont writes itself: the family, points, pixels, and that it is a plain one.
  const auto qt_font = [](const std::string &family) { return family + "," + std::to_string(kFontPoints) + ",-1,5,50,0,0,0,0,0"; };
  if (const std::string font = store_.text(kFont); !font.empty())
    for (const char *key : {"font", "menuFont", "toolBarFont"}) lines.push_back({"kdeglobals", "General", key, qt_font(font)});
  if (const std::string font = store_.text(kFixedFont); !font.empty()) lines.push_back({"kdeglobals", "General", "fixed", qt_font(font)});
  // KDE's programs don't look into the X resources.
  if (const std::string cursors = store_.text(kCursorTheme); !cursors.empty()) lines.push_back({"kcminputrc", "Mouse", "cursorTheme", cursors});
  if (const std::uint32_t size = store_.number(kCursorSize); size != 0) lines.push_back({"kcminputrc", "Mouse", "cursorSize", std::to_string(size)});
  if (!borrowed_.hold(lines)) complain("the settings of Qt programs");
  if (!store_.on(kQtColours) && !write_kde_scheme("")) complain("the colours for KDE");  // nobody names it now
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
