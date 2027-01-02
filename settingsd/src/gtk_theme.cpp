// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "gtk_theme.hpp"

#include <NTK/N_Relief.H>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <system_error>
#include <vector>

#include "gtk2_theme.hpp"
#include "gtk_shape.hpp"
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
*:link, link, button.link, button.link label { color: @accent_color; }

headerbar, .titlebar, headerbar:backdrop, .titlebar:backdrop {
  background-image: none; background-color: @headerbar_bg_color; color: @headerbar_fg_color;
  border-color: @borders; box-shadow: none; }
toolbar, .toolbar, menubar, statusbar, actionbar > revealer > box, .inline-toolbar, searchbar > revealer > box {
  background-image: none; background-color: @window_bg_color; color: @window_fg_color; border-color: @borders;
  box-shadow: none; }

button, combobox button, spinbutton button {
  background-image: none; background-color: @nde_key; color: @window_fg_color;
  border: KEYEDGEpx solid @nde_key_edge; border-radius: KEYpx; box-shadow: none; outline-color: @accent_color; }
button:hover { background-image: none; background-color: @nde_key_hover; }
button:active { background-image: none; background-color: @nde_key_press; }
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
.linked:not(.vertical) > button:not(:first-child), .linked:not(.vertical) > entry:not(:first-child),
.linked:not(.vertical) > combobox:not(:first-child) > box > button { border-top-left-radius: 0; border-bottom-left-radius: 0; }
.linked:not(.vertical) > button:not(:last-child), .linked:not(.vertical) > entry:not(:last-child),
.linked:not(.vertical) > combobox:not(:last-child) > box > button { border-top-right-radius: 0; border-bottom-right-radius: 0; border-right-width: 0; }

.linked:not(.vertical) > combobox:first-child > box > button { border-top-left-radius: KEYpx; border-bottom-left-radius: KEYpx; }
.linked:not(.vertical) > combobox:last-child > box > button { border-top-right-radius: KEYpx; border-bottom-right-radius: KEYpx; }

entry, spinbutton:not(.vertical) {
  background-image: none; background-color: @nde_field; color: @view_fg_color; caret-color: @view_fg_color;
  border: FIELDEDGEpx solid @nde_field_edge; border-radius: FIELDpx; box-shadow: none; }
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
scale:disabled highlight { background-color: @borders; border-color: @borders; }
scale slider, switch slider {
  background-image: none; background-color: @headerbar_bg_color; border: 1px solid @borders; border-radius: 99px; box-shadow: none; }
switch { background-image: none; background-color: @view_bg_color; border: 1px solid @borders; border-radius: 99px;
  color: @nde_quiet; box-shadow: none; }
switch:disabled { background-color: @window_bg_color; }
switch:checked { background-color: @accent_bg_color; border-color: @accent_bg_color; color: @accent_fg_color; }

checkbutton check, treeview.view check, .view check, menuitem check, radiobutton radio, treeview.view radio, checkbutton radio {
  background-image: none; background-color: @view_bg_color; border: 1px solid @nde_quiet; color: @accent_fg_color; box-shadow: none; }
checkbutton check, treeview.view check { border-radius: CHECKpx; }
checkbutton check:checked, checkbutton check:indeterminate, treeview.view check:checked, treeview.view check:indeterminate,
radiobutton radio:checked, radiobutton radio:indeterminate, treeview.view radio:indeterminate, menuitem check:checked, menuitem radio:checked,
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

// The shadow never fades into another one: a window with its own frame, such as
// Firefox's, gets another size with each step of that.
constexpr const char *kRules3 = R"(
decoration, decoration:backdrop { transition: none; }
popover.background { background-color: @popover_bg_color; color: @popover_fg_color; border: 1px solid @borders;
  border-radius: POPUPpx; }
.csd menu, .csd .menu { border-radius: SMALLpx; }
window.csd > .titlebar:not(headerbar), window.csd > headerbar.titlebar { border-radius: PLANEpx PLANEpx 0 0; }
window.maximized > .titlebar, window.fullscreen > .titlebar, window.tiled > .titlebar { border-radius: 0; }
decoration { border-radius: PLANEpx PLANEpx 0 0; box-shadow: 0 6px 18px 2px rgba(0, 0, 0, 0.35), 0 0 0 1px @borders; }
decoration:backdrop { box-shadow: 0 3px 9px 1px rgba(0, 0, 0, 0.25), 0 0 0 1px @borders, 0 6px 18px 2px transparent; }
.solid-csd decoration { border-radius: 0; background-color: @borders; box-shadow: inset 0 0 0 1px @borders; }
.maximized decoration, .fullscreen decoration, .tiled decoration { border-radius: 0; box-shadow: none; }
menu decoration, .popup decoration, tooltip decoration { border-radius: SMALLpx; box-shadow: 0 3px 9px 1px rgba(0, 0, 0, 0.3), 0 0 0 1px @borders; }
button.titlebutton { border-radius: KEYpx; min-width: 28px; min-height: 28px; padding: 0; color: @window_fg_color; }
button.titlebutton:backdrop { color: @nde_quiet; }
button.titlebutton.close:hover { background-color: @destructive_bg_color; color: @destructive_fg_color; }
button.color { padding: 4px; }
button.color > colorswatch:only-child, button.color > colorswatch:only-child overlay { border-radius: SMALLpx; box-shadow: none; }
combobox arrow { color: @nde_quiet; }
.osd, .osd toolbar, .osd button { background-image: none; background-color: @popover_bg_color; color: @popover_fg_color; }
placessidebar row:selected, placessidebar row:selected image { color: @accent_fg_color; }
.app-notification { background-image: none; background-color: @popover_bg_color; color: @popover_fg_color;
  border: 1px solid @borders; border-top-width: 0; border-radius: 0 0 PLANEpx PLANEpx; box-shadow: none; }
levelbar trough { border-radius: 99px; padding: 2px; }
levelbar block.empty { background-color: transparent; border-color: transparent; }
rubberband, .rubberband { background-color: alpha(@accent_bg_color, 0.25); border: 1px solid @accent_bg_color; }
textview border { background-color: @sidebar_bg_color; color: @nde_quiet; }
textview.view, textview.view text { background-color: @view_bg_color; color: @view_fg_color; }
)";

constexpr const char *kRules4 = R"(
popover > contents, popover > arrow { background-color: @popover_bg_color; color: @popover_fg_color; border: 1px solid @borders; }
popover > contents { border-radius: POPUPpx; }
dropdown > button { border-radius: KEYpx; }
listview > row, columnview > listview > row { background-color: transparent; }
listview > row:selected, columnview > listview > row:selected { background-color: @accent_bg_color; color: @accent_fg_color; }
.boxed-list, .card { background-color: @card_bg_color; border: 1px solid @borders; border-radius: PLANEpx; }
)";

// Light and shade on the edges, for styles that have them.
constexpr const char *kBevelRules = R"(
button, combobox button, button:hover, button:checked, button.suggested-action {
  border: 2px solid; border-color: @nde_light @nde_dark @nde_dark @nde_light; border-radius: 0; }
button:active, button:checked, entry, spinbutton:not(.vertical) {
  border: 2px solid; border-color: @nde_shade @nde_light @nde_light @nde_shade; border-radius: 0; }
button.flat:not(:checked), button.titlebutton, toolbar button:not(:checked) { border-color: transparent; }
scrollbar slider, scale slider, switch, switch slider, scale trough, progressbar trough, progressbar progress { border-radius: 0; }
)";

// GTK's own theme names some things more closely than we do, and would win. A
// class that nothing has makes each of our rules weigh more, and changes neither
// what they are about nor which of them wins over which.
std::string stronger(const std::string &rules) {
  constexpr std::string_view kWeight = ":not(.nde):not(.nde):not(.nde)";
  std::string out;
  bool selectors = true;
  for (const char c : rules) {
    if (selectors && (c == ',' || c == '{')) {
      const std::size_t end = out.find_last_not_of(" \n");
      out.insert(end + 1, kWeight);
    }
    if (c == '{') selectors = false;
    if (c == '}') selectors = true;
    out += c;
  }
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
  const GtkShape key = gtk_shape(N_PART_KEY), field = gtk_shape(N_PART_WELL);
  define("nde_key", hex(key.face));
  define("nde_key_hover", hex(key.hover));
  define("nde_key_press", hex(key.press));
  define("nde_key_edge", hex(key.edge));
  define("nde_field", hex(field.face));
  define("nde_field_edge", hex(field.edge));
  define("nde_light", hex(roles[RELIEF_KEY_HIGHLIGHT]));
  define("nde_shade", hex(roles[RELIEF_KEY_LIP]));
  define("nde_dark", hex(roles[RELIEF_KEY_EDGE]));
  define("nde_tip", hex(roles[RELIEF_TOOLTIP]));
  define("nde_tip_text", hex(roles[RELIEF_TOOLTIP_TEXT]));
  define("nde_hover", "alpha(@window_fg_color, 0.08)");
  define("nde_slider", "alpha(@window_fg_color, 0.3)");
  return out;
}

std::string with_sizes(std::string text) {
  constexpr int kPill = 99;  // GTK makes the most of it that fits
  const GtkShape key = gtk_shape(N_PART_KEY), field = gtk_shape(N_PART_WELL);
  const std::array<std::pair<std::string_view, int>, 8> radii{
      {{"SMALLpx", N_Relief::radius(RELIEF_RADIUS_SMALL)},
       {"CHECKpx", check_radius()},
       {"KEYEDGEpx", key.width},
       {"KEYpx", std::min(key.radius, kPill)},
       {"FIELDEDGEpx", field.width},
       {"FIELDpx", std::min(field.radius, kPill)},
       {"POPUPpx", std::min(popup_radius(), kPill)},
       {"PLANEpx", N_Relief::radius(RELIEF_RADIUS_PLANE)}}};
  for (const auto &[name, radius] : radii)
    for (std::size_t at = 0; (at = text.find(name, at)) != std::string::npos;)
      text.replace(at, name.size(), std::to_string(radius) + "px");
  return text;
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

std::string gtk_theme_name(const std::string &theme, const std::string &accent, const std::string &shape) {
  // Programs take "-dark" at the end for a dark theme.
  const std::string colour = accent.starts_with('#') ? accent.substr(1) : accent;  // no such sign in a folder's name
  return "NDE-" + theme + "-" + colour + "-" + shape + (N_Relief::is_dark() ? "-dark" : "");
}

bool write_gtk_theme(const fs::path &themes, const std::string &name) {
  const bool dark = N_Relief::is_dark();
  const fs::path folder = themes / name;
  const std::string rules = colours() + stronger(with_sizes(kRules)) + (gtk_shape(N_PART_KEY).bevel ? stronger(kBevelRules) : std::string());
  const std::string gtk3 = std::string("@import url(\"resource:///org/gtk/libgtk/theme/Adwaita/gtk-contained") +
                           (dark ? "-dark" : "") + ".css\");\n" + rules + stronger(with_sizes(kRules3));
  const std::string gtk4 = std::string("@import url(\"resource:///org/gtk/libgtk/theme/Default/Default-") +
                           (dark ? "dark" : "light") + ".css\");\n" + rules + stronger(with_sizes(kRules4));
  const bool ok = write_file(folder / "index.theme", "[Desktop Entry]\nType=X-GNOME-Metatheme\nName=" + name +
                                                         "\nComment=ReliefUI, made by the Nexo Desktop Environment\n" + kMark +
                                                         "\n\n[X-GNOME-Metatheme]\nGtkTheme=" + name + "\n") &&
                  write_gtk2_theme(folder / "gtk-2.0", roles_in_use()) && write_file(folder / "gtk-3.0" / "gtk.css", gtk3) &&
                  write_file(folder / "gtk-4.0" / "gtk.css", gtk4);
  remove_ours(themes, name);
  return ok;
}

std::string gtk_colours() { return colours(); }

}  // namespace nde
