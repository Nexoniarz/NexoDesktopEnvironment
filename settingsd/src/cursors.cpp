// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "cursors.hpp"

#include <NTK/platform.H>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xfixes.h>

#include <array>
#include <charconv>

#include <memory>

#include "resources.hpp"

namespace nde {

namespace {

// Those of the cursor font that programs use, and those of CSS and freedesktop.org.
constexpr std::array kNames{
    "X_cursor", "arrow", "based_arrow_down", "based_arrow_up", "bottom_left_corner", "bottom_right_corner", "bottom_side",
    "center_ptr", "circle", "cross", "cross_reverse", "crosshair", "diamond_cross", "dotbox", "double_arrow", "draft_large",
    "draft_small", "fleur", "hand1", "hand2", "icon", "left_ptr", "left_ptr_watch", "left_side", "pencil", "pirate", "plus",
    "question_arrow", "right_ptr", "right_side", "sb_down_arrow", "sb_h_double_arrow", "sb_left_arrow", "sb_right_arrow",
    "sb_up_arrow", "sb_v_double_arrow", "sizing", "target", "tcross", "top_left_arrow", "top_left_corner", "top_right_corner",
    "top_side", "watch", "xterm",
    "alias", "all-scroll", "cell", "closedhand", "col-resize", "context-menu", "copy", "default", "e-resize", "ew-resize",
    "forbidden", "grab", "grabbing", "h_double_arrow", "help", "move", "n-resize", "ne-resize", "nesw-resize", "no-drop",
    "not-allowed", "ns-resize", "nw-resize", "nwse-resize", "openhand", "pointer", "pointing_hand", "progress", "row-resize",
    "s-resize", "se-resize", "size_all", "size_bdiag", "size_fdiag", "size_hor", "size_ver", "split_h", "split_v", "sw-resize",
    "text", "up_arrow", "v_double_arrow", "vertical-text", "w-resize", "wait", "whats_this", "zoom-in", "zoom-out"};

struct FreeX {
  void operator()(unsigned char *data) const noexcept { XFree(data); }
};

}  // namespace

std::string read_resources() {
  Atom type = None;
  int format = 0;
  unsigned long count = 0, left = 0;
  unsigned char *data = nullptr;
  constexpr long kMost = 1L << 18;  // units of four bytes
  if (XGetWindowProperty(n_display, RootWindow(n_display, 0), XA_RESOURCE_MANAGER, 0, kMost, False, XA_STRING, &type, &format,
                         &count, &left, &data) != Success)
    return {};
  const std::unique_ptr<unsigned char, FreeX> owner(data);
  return data && format == 8 ? std::string(reinterpret_cast<const char *>(data), count) : std::string();
}

void Cursors::set(const std::string &theme, std::uint32_t size) {
  // Read each time: xrdb may have changed the others.
  const std::string text = read_resources();
  std::string out = text;
  const auto show = [&](Line &line, const std::optional<std::string> &wanted) {
    if (wanted == line.ours) return;
    if (!line.ours) line.before = resource(out, line.name);
    out = with_resource(out, line.name, wanted ? wanted : line.before);
    line.ours = wanted;
  };
  show(theme_, theme.empty() ? std::nullopt : std::optional(theme));
  show(size_, size == 0 ? std::nullopt : std::optional(std::to_string(size)));
  if (out == text) return;
  XChangeProperty(n_display, RootWindow(n_display, 0), XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                  reinterpret_cast<const unsigned char *>(out.data()), static_cast<int>(out.size()));
  renew(out);
  XFlush(n_display);
}

// Programs that run keep the cursors they have loaded. The server can exchange the picture
// of all cursors that Xcursor has given a name, in every program.
void Cursors::renew(const std::string &resources) {
  int event = 0, error = 0, major = 0, minor = 0;
  constexpr int kWithNames = 2;  // the version of XFixes
  if (!XFixesQueryExtension(n_display, &event, &error) || !XFixesQueryVersion(n_display, &major, &minor) || major < kWithNames) return;
  const std::optional<std::string> theme = resource(resources, "Xcursor.theme"), size = resource(resources, "Xcursor.size");
  XcursorSetTheme(n_display, theme ? theme->c_str() : nullptr);
  int pixels = 0;
  if (size) std::from_chars(size->data(), size->data() + size->size(), pixels);
  if (pixels > 0) XcursorSetDefaultSize(n_display, pixels);
  for (const char *name : kNames)
    if (const Cursor cursor = XcursorLibraryLoadCursor(n_display, name)) {
      XFixesChangeCursorByName(n_display, cursor, name);
      XFreeCursor(n_display, cursor);
    }
}

}  // namespace nde
