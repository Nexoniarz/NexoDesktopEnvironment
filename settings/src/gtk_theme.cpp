// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "gtk_theme.hpp"

#include <NTK/N_Relief.H>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <system_error>
#include <vector>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr const char *kMark = "X-Nexo-Generated=true";  // in index.theme: ours to remove

// Both GTK 3 and 4 understand these. They stand on top of GTK's own theme, which
// keeps the sizes and whatever isn't named here.
constexpr const char *kRules = R"(
* { text-shadow: none; -gtk-icon-shadow: none; }
.background, window { background-color: @window_bg_color; color: @window_fg_color; }
.background:backdrop, window:backdrop { color: @window_fg_color; }
.view, iconview, treeview.view, list, listview, columnview, textview, textview text, gridview {
  background-color: @view_bg_color; color: @view_fg_color; }
row { color: @view_fg_color; }
row:hover { background-color: @nde_hover; }
.view:selected, .view:selected:focus, iconview:selected, iconview:selected:focus, treeview.view:selected,
row:selected, row:selected:hover, selection, *:selected > selection, calendar:selected, flowboxchild:selected,
gridview > child:selected {
  background-color: @accent_bg_color; color: @accent_fg_color; }
row:selected label, row:selected image { color: @accent_fg_color; }
.sidebar, placessidebar list, stacksidebar list, .sidebar list {
  background-color: @sidebar_bg_color; color: @sidebar_fg_color; }
.dim-label { color: @nde_quiet; opacity: 1; }
link, button.link { color: @accent_color; }

headerbar, .titlebar, headerbar:backdrop, .titlebar:backdrop {
  background-image: none; background-color: @headerbar_bg_color; color: @headerbar_fg_color;
  border-color: @borders; box-shadow: none; }
toolbar, .toolbar, menubar, statusbar, actionbar > revealer > box, .inline-toolbar, searchbar > revealer > box {
  background-image: none; background-color: @window_bg_color; color: @window_fg_color; border-color: @borders;
  box-shadow: none; }

button, combobox button, spinbutton button {
  background-image: none; background-color: @headerbar_bg_color; color: @window_fg_color;
  border: 1px solid @borders; border-radius: KEYpx; box-shadow: none; outline-color: @accent_color; }
button:hover { background-image: none; background-color: @nde_key_hover; }
button:active { background-image: none; background-color: @nde_hover; }
button:checked, button:checked:hover, button.suggested-action {
  background-image: none; background-color: @accent_bg_color; color: @accent_fg_color; border-color: @accent_bg_color; }
button.destructive-action {
  background-image: none; background-color: @destructive_bg_color; color: @destructive_fg_color;
  border-color: @destructive_bg_color; }
button:checked label, button:checked image, button.suggested-action label { color: @accent_fg_color; }
button:disabled, button:disabled:checked { background-image: none; background-color: @window_bg_color; color: @nde_quiet; }
button:backdrop { background-image: none; box-shadow: none; }
button.flat:not(:checked), button.titlebutton, windowcontrols button, .flat > button:not(:checked), toolbar button:not(:checked),
notebook > header button.flat, calendar > header > button, .path-bar button.flat {
  background-color: transparent; border-color: transparent; }
button.flat:hover:not(:checked), button.titlebutton:hover, toolbar button:hover:not(:checked) { background-color: @nde_hover; }
.linked:not(.vertical) > button:not(:first-child) { border-top-left-radius: 0; border-bottom-left-radius: 0; }
.linked:not(.vertical) > button:not(:last-child) { border-top-right-radius: 0; border-bottom-right-radius: 0; border-right-width: 0; }

entry, spinbutton:not(.vertical) {
  background-image: none; background-color: @view_bg_color; color: @view_fg_color; caret-color: @view_fg_color;
  border: 1px solid @borders; border-radius: KEYpx; box-shadow: none; }
entry:focus, entry:focus-within, spinbutton:not(.vertical):focus, spinbutton:not(.vertical):focus-within {
  border-color: @accent_color; box-shadow: inset 0 0 0 1px @accent_color; outline: none; }
entry:disabled, spinbutton:disabled { background-color: @window_bg_color; color: @nde_quiet; }
spinbutton:not(.vertical) entry, spinbutton:not(.vertical) entry:focus {
  border: none; box-shadow: none; background-color: transparent; }
spinbutton:not(.vertical) button { border-width: 0 0 0 1px; border-radius: 0; background-color: transparent; }
entry progress { border-color: @accent_color; }

menu, .menu, .context-menu {
  background-color: @popover_bg_color; color: @popover_fg_color; border: 1px solid @borders; }
menuitem, modelbutton { color: @popover_fg_color; border-radius: SMALLpx; }
menubar > menuitem:hover, menubar > item:hover, menuitem:hover, modelbutton:hover {
  background-image: none; background-color: @accent_bg_color; color: @accent_fg_color; box-shadow: none; }
menuitem:hover > *, modelbutton:hover > * { color: @accent_fg_color; }
menuitem:disabled { color: @nde_quiet; }

notebook, notebook > stack:not(:only-child) { background-color: @window_bg_color; }
notebook > header { background-image: none; background-color: @sidebar_bg_color; border-color: @borders; }
notebook > header tab { color: @nde_quiet; }
notebook > header tab:checked { background-image: none; background-color: @window_bg_color; color: @window_fg_color; }
notebook > header.top > tabs > tab:checked { box-shadow: inset 0 -3px @accent_bg_color; }
notebook > header.bottom > tabs > tab:checked { box-shadow: inset 0 3px @accent_bg_color; }
notebook > header.left > tabs > tab:checked { box-shadow: inset -3px 0 @accent_bg_color; }
notebook > header.right > tabs > tab:checked { box-shadow: inset 3px 0 @accent_bg_color; }

scrollbar { background-image: none; background-color: transparent; border-color: transparent; }
scrollbar slider { background-color: @nde_slider; border-radius: 99px; }
scrollbar slider:hover, scrollbar slider:active { background-color: @nde_quiet; }

scale trough, progressbar trough, levelbar trough {
  background-image: none; background-color: @view_bg_color; border: 1px solid @borders; border-radius: 99px; box-shadow: none; }
scale highlight, progressbar progress, levelbar block.filled {
  background-image: none; background-color: @accent_bg_color; border-color: @accent_bg_color; border-radius: 99px; }
scale slider, switch slider {
  background-image: none; background-color: @headerbar_bg_color; border: 1px solid @borders; border-radius: 99px; box-shadow: none; }
switch { background-image: none; background-color: @view_bg_color; border: 1px solid @borders; border-radius: 99px;
  color: @nde_quiet; box-shadow: none; }
switch:checked { background-color: @accent_bg_color; border-color: @accent_bg_color; color: @accent_fg_color; }

checkbutton check, treeview.view check, .view check, menuitem check, radiobutton radio, treeview.view radio, checkbutton radio {
  background-image: none; background-color: @view_bg_color; border: 1px solid @nde_quiet; color: @accent_fg_color; box-shadow: none; }
checkbutton check, treeview.view check { border-radius: CHECKpx; }
checkbutton check:checked, checkbutton check:indeterminate, treeview.view check:checked, radiobutton radio:checked,
checkbutton radio:checked, treeview.view radio:checked { background-image: none; background-color: @accent_bg_color; border-color: @accent_bg_color; }

treeview.view header button, columnview > header > button {
  background-color: @sidebar_bg_color; color: @nde_quiet; border-radius: 0; border-width: 0 1px 1px 0; }
frame, frame > border, scrolledwindow.frame, separator, paned > separator { border-color: @borders; }
separator, paned > separator { background-image: none; background-color: @borders; }
expander { color: @nde_quiet; }
calendar { background-color: @view_bg_color; color: @view_fg_color; border-color: @borders; }
infobar > revealer > box { background-color: @card_bg_color; color: @card_fg_color; border-color: @borders; }
tooltip, tooltip.background { background-color: @nde_tip; color: @nde_tip_text; border: none; border-radius: SMALLpx; }
tooltip * { color: @nde_tip_text; background-color: transparent; }
)";

constexpr const char *kRules3 = R"(
popover.background { background-color: @popover_bg_color; color: @popover_fg_color; border: 1px solid @borders;
  border-radius: PLANEpx; }
.csd menu, .csd .menu { border-radius: SMALLpx; }
decoration { border-radius: PLANEpx PLANEpx 0 0; }
)";

constexpr const char *kRules4 = R"(
popover > contents, popover > arrow { background-color: @popover_bg_color; color: @popover_fg_color; border: 1px solid @borders; }
popover > contents { border-radius: PLANEpx; }
dropdown > button { border-radius: KEYpx; }
listview > row, columnview > listview > row { background-color: transparent; }
listview > row:selected, columnview > listview > row:selected { background-color: @accent_bg_color; color: @accent_fg_color; }
.boxed-list, .card { background-color: @card_bg_color; border: 1px solid @borders; border-radius: PLANEpx; }
)";

using Roles = std::array<unsigned, RELIEF_ROLE_COUNT>;

Roles roles_in_use() {
  Roles out{};
  N_Relief::roles_for(N_Relief::theme(), N_Relief::accent(), N_Relief::high_contrast(), out.data());
  return out;
}

std::string hex(unsigned colour) {
  std::array<char, 8> text{};
  std::snprintf(text.data(), text.size(), "#%06x", colour & 0xFFFFFFU);
  return text.data();
}

std::string colours() {
  const Roles roles = roles_in_use();
  std::string out = N_Relief::export_theme(RELIEF_EXPORT_GTK);
  const auto define = [&out](const char *name, const std::string &value) {
    out += std::string("@define-color ") + name + " " + value + ";\n";
  };
  define("nde_quiet", hex(roles[RELIEF_TEXT_SECONDARY]));
  define("nde_key_hover", hex(roles[RELIEF_KEY_HOVER]));
  define("nde_tip", hex(roles[RELIEF_TOOLTIP]));
  define("nde_tip_text", hex(roles[RELIEF_TOOLTIP_TEXT]));
  define("nde_hover", "alpha(@window_fg_color, 0.08)");
  define("nde_slider", "alpha(@window_fg_color, 0.3)");
  return out;
}

std::string with_radii(std::string text) {
  constexpr int kRoundestCheck = 4;  // more would make a circle of it, which means "one of these"
  const int small = N_Relief::radius(RELIEF_RADIUS_SMALL);
  const std::array<std::pair<std::string_view, int>, 4> radii{
      {{"SMALLpx", small},
       {"CHECKpx", std::min(small, kRoundestCheck)},
       {"KEYpx", N_Relief::radius(RELIEF_RADIUS_KEY)},
       {"PLANEpx", N_Relief::radius(RELIEF_RADIUS_PLANE)}}};
  for (const auto &[name, radius] : radii)
    for (std::size_t at = 0; (at = text.find(name, at)) != std::string::npos;)
      text.replace(at, name.size(), std::to_string(radius) + "px");
  return text;
}

// GTK 2 draws by itself: it gets the colours, but no round corners.
std::string gtk2() {
  const Roles r = roles_in_use();
  const auto line = [](const char *what, const char *state, unsigned colour) {
    return std::string("  ") + what + "[" + state + "] = \"" + hex(colour) + "\"\n";
  };
  const auto style = [&](const char *name, int ground, int hover) {
    std::string out = std::string("style \"") + name + "\"\n{\n";
    out += line("bg", "NORMAL", r[static_cast<std::size_t>(ground)]) + line("bg", "PRELIGHT", r[static_cast<std::size_t>(hover)]) +
           line("bg", "ACTIVE", r[RELIEF_PLANE]) + line("bg", "SELECTED", r[RELIEF_ACCENT]) +
           line("bg", "INSENSITIVE", r[RELIEF_GROUND]);
    for (const char *text : {"fg", "text"})
      out += line(text, "NORMAL", r[RELIEF_TEXT]) + line(text, "PRELIGHT", r[RELIEF_TEXT]) + line(text, "ACTIVE", r[RELIEF_TEXT]) +
             line(text, "SELECTED", r[RELIEF_ON_ACCENT]) + line(text, "INSENSITIVE", r[RELIEF_TEXT_SECONDARY]);
    out += line("base", "NORMAL", r[RELIEF_WELL]) + line("base", "PRELIGHT", r[RELIEF_WELL]) +
           line("base", "ACTIVE", r[RELIEF_ACCENT]) + line("base", "SELECTED", r[RELIEF_ACCENT]) +
           line("base", "INSENSITIVE", r[RELIEF_GROUND]);
    return out + "}\n";
  };
  std::string out = "# ReliefUI's colours, written by nexo-settingsd.\n";
  out += style("nde-default", RELIEF_GROUND, RELIEF_KEY_HOVER) + style("nde-key", RELIEF_KEY, RELIEF_KEY_HOVER);
  out += "style \"nde-menu-item\"\n{\n" + line("bg", "PRELIGHT", r[RELIEF_ACCENT]) + line("fg", "PRELIGHT", r[RELIEF_ON_ACCENT]) +
         line("text", "PRELIGHT", r[RELIEF_ON_ACCENT]) + "}\n";
  out += "style \"nde-progress\"\n{\n" + line("bg", "PRELIGHT", r[RELIEF_ACCENT]) + line("bg", "SELECTED", r[RELIEF_ACCENT]) + "}\n";
  out += "style \"nde-tip\"\n{\n" + line("bg", "NORMAL", r[RELIEF_TOOLTIP]) + line("fg", "NORMAL", r[RELIEF_TOOLTIP_TEXT]) + "}\n";
  out += "class \"GtkWidget\" style \"nde-default\"\n"
         "widget_class \"*<GtkButton>*\" style \"nde-key\"\n"
         "widget_class \"*<GtkMenuItem>*\" style \"nde-menu-item\"\n"
         "class \"GtkProgressBar\" style \"nde-progress\"\n"
         "widget \"gtk-tooltip*\" style \"nde-tip\"\n";
  return out;
}

void remove_ours(const fs::path &themes, const std::string &except) {
  std::vector<fs::path> old;
  std::error_code error;
  for (fs::directory_iterator it(themes, error); !error && it != fs::directory_iterator(); it.increment(error)) {
    const std::string name = it->path().filename().string();
    std::error_code link;
    if (!name.starts_with("NDE-") || name == except || fs::is_symlink(it->path(), link)) continue;
    bool ours = false;
    read_lines(it->path() / "index.theme", [&ours](std::string_view key, const std::string &value) {
      ours = ours || std::string(key) + "=" + value == kMark;
    });
    if (ours) old.push_back(it->path());
  }
  for (const fs::path &folder : old) fs::remove_all(folder, error);  // one that stays does no harm
}

}  // namespace

std::string gtk_theme_name(const std::string &theme, const std::string &accent, const std::string &corners) {
  // Programs take "-dark" at the end for a dark theme.
  return "NDE-" + theme + "-" + accent + "-" + corners + (N_Relief::is_dark() ? "-dark" : "");
}

bool write_gtk_theme(const fs::path &themes, const std::string &name) {
  const bool dark = N_Relief::is_dark();
  const fs::path folder = themes / name;
  const std::string rules = colours() + with_radii(kRules);
  const std::string gtk3 = std::string("@import url(\"resource:///org/gtk/libgtk/theme/Adwaita/gtk-contained") +
                           (dark ? "-dark" : "") + ".css\");\n" + rules + with_radii(kRules3);
  const std::string gtk4 = std::string("@import url(\"resource:///org/gtk/libgtk/theme/Default/Default-") +
                           (dark ? "dark" : "light") + ".css\");\n" + rules + with_radii(kRules4);
  const bool ok = write_file(folder / "index.theme", "[Desktop Entry]\nType=X-GNOME-Metatheme\nName=" + name +
                                                         "\nComment=ReliefUI, made by the Nexo Desktop Environment\n" + kMark +
                                                         "\n\n[X-GNOME-Metatheme]\nGtkTheme=" + name + "\n") &&
                  write_file(folder / "gtk-2.0" / "gtkrc", gtk2()) && write_file(folder / "gtk-3.0" / "gtk.css", gtk3) &&
                  write_file(folder / "gtk-4.0" / "gtk.css", gtk4);
  remove_ours(themes, name);
  return ok;
}

std::string adwaita_colours() { return N_Relief::export_theme(RELIEF_EXPORT_GTK); }

}  // namespace nde
