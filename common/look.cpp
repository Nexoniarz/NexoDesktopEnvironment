// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "look.hpp"

#include "colour_schemes.hpp"
#include "colours.hpp"
#include "send_cue.hpp"

#include <NTK/N_Icon.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/shape.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <numbers>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace nde {

namespace {

constexpr std::array<std::pair<std::string_view, Relief_Theme>, 3> kThemes{
    {{"light", RELIEF_LIGHT}, {"dark", RELIEF_DARK}, {"oled", RELIEF_OLED}}};
constexpr std::array<std::pair<std::string_view, Relief_Accent>, 6> kAccents{
    {{"mono", RELIEF_MONO}, {"blue", RELIEF_BLUE}, {"signal", RELIEF_SIGNAL},
     {"green", RELIEF_GREEN}, {"violet", RELIEF_VIOLET}, {"rose", RELIEF_ROSE}}};

constexpr std::array<Relief_Radius, 3> kRadii{RELIEF_RADIUS_SMALL, RELIEF_RADIUS_KEY, RELIEF_RADIUS_PLANE};

struct Corners {
  std::string_view name;
  int small, key, plane;  // radii, as in NTK's themes
};
constexpr std::array<Corners, 3> kCorners{{{"square", 2, 3, 4}, {"soft", 5, 8, 12}, {"round", 8, 12, 18}}};

// Rows of whole pixels.
std::vector<XRectangle> rounded(int width, int height, int radius) {
  std::vector<XRectangle> out;
  const auto add = [&out](int x, int y, int w, int h) {
    out.push_back({static_cast<short>(x), static_cast<short>(y), static_cast<unsigned short>(w),
                   static_cast<unsigned short>(h)});
  };
  for (int row = 0; row < radius; ++row) {
    const double dy = radius - row - 0.5;
    const int inset = radius - static_cast<int>(std::lround(std::sqrt(radius * radius - dy * dy)));
    add(inset, row, width - 2 * inset, 1);
    add(inset, height - 1 - row, width - 2 * inset, 1);
  }
  add(0, radius, width, height - 2 * radius);
  return out;
}

}  // namespace

bool composited() {
  const std::string name = "_NET_WM_CM_S" + std::to_string(n_screen);
  return XGetSelectionOwner(n_display, XInternAtom(n_display, name.c_str(), False)) != None;
}

namespace {

N_Theme &ours() {
  static N_Theme rounder("NDE");
  return rounder;
}

// The corners that the user wants.
void use_corners(N_Theme &rounder, const std::string &name) {
  // NTK keeps one of each theme, so its own corners are kept for when they are wanted again.
  constexpr std::array kParts{N_PART_KEY, N_PART_ACCENT_KEY, N_PART_WELL, N_PART_POPUP, N_PART_CHECK};
  struct Own {
    std::array<int, 3> radii{};
    std::array<int, kParts.size()> parts{};
  };
  static std::map<N_Theme *, Own> known;
  const auto [own, is_new] = known.try_emplace(&rounder);
  for (std::size_t i = 0; i < 3; ++i) {
    if (is_new) own->second.radii[i] = rounder.radius_px(kRadii[i], -1);
    rounder.radius(kRadii[i], own->second.radii[i]);
  }
  for (std::size_t i = 0; i < kParts.size(); ++i) {
    N_Part_Style part = rounder.style(kParts[i]);
    if (is_new) own->second.parts[i] = part.radius;
    const bool all_alike = !name.empty();  // without those that single parts have
    part.radius = all_alike ? -1 : own->second.parts[i];
    rounder.style(kParts[i], part);
  }
  const auto it = std::ranges::find(kCorners, name, &Corners::name);
  if (it != kCorners.end()) {
    rounder.radius(RELIEF_RADIUS_SMALL, it->small);
    rounder.radius(RELIEF_RADIUS_KEY, it->key);
    rounder.radius(RELIEF_RADIUS_PLANE, it->plane);
  }
}

constexpr std::array kTexts{RELIEF_TEXT, RELIEF_TEXT_SECONDARY, RELIEF_TEXT_MUTED};

// Black or white letters, whichever can be read better on the theme's ground; those of less
// weight are mixed with it.
void use_clear_text(N_Theme &theme) {
  constexpr std::array<double, kTexts.size()> kStrength{1, 0.82, 0.68};
  constexpr unsigned kWhite = 0xFFFFFF, kByte = 0xFF;
  std::array<std::array<unsigned, RELIEF_THEME_COUNT>, kTexts.size()> colours{};
  for (int base = 0; base < RELIEF_THEME_COUNT; ++base) {
    std::array<unsigned, RELIEF_ROLE_COUNT> made{};
    const auto kind = static_cast<Relief_Theme>(base);
    N_Relief::roles_for(kind, N_Relief::accent(), false, made.data());
    const unsigned ground = theme.role(RELIEF_PLANE, kind, false, made[RELIEF_PLANE]) & kWhite;
    const unsigned letters = contrast(0, ground) >= contrast(kWhite, ground) ? 0 : kWhite;
    for (std::size_t i = 0; i < kTexts.size(); ++i)
      for (const unsigned shift : {0U, 8U, 16U}) {
        const double mixed = kStrength[i] * (letters >> shift & kByte) + (1 - kStrength[i]) * (ground >> shift & kByte);
        colours[i][static_cast<std::size_t>(base)] |= static_cast<unsigned>(std::lround(mixed)) << shift;
      }
  }
  for (std::size_t i = 0; i < kTexts.size(); ++i)
    theme.color(kTexts[i], colours[i][RELIEF_LIGHT], static_cast<int>(colours[i][RELIEF_DARK]), static_cast<int>(colours[i][RELIEF_OLED]));
}

// The user's fonts and letters over those of the theme.
void use_letters(N_Theme &theme, const Look &look) {
  constexpr unsigned kNone = 0xFF000000;  // no colour: the theme leaves it to ReliefUI
  struct Own {
    std::string font, fixed;
    std::array<std::array<unsigned, RELIEF_THEME_COUNT>, kTexts.size()> texts{};
  };
  static std::map<N_Theme *, Own> known;
  const auto [it, is_new] = known.try_emplace(&theme);
  Own &own = it->second;
  if (is_new) {
    own.font = theme.font() ? theme.font() : "";
    own.fixed = theme.mono_font() ? theme.mono_font() : "";
    for (std::size_t i = 0; i < kTexts.size(); ++i)
      for (int base = 0; base < RELIEF_THEME_COUNT; ++base)
        own.texts[i][static_cast<std::size_t>(base)] = theme.role(kTexts[i], static_cast<Relief_Theme>(base), false, kNone);
  }
  // Without the user's font, that of the style is still there.
  const auto first = [](const std::string &wanted, const std::string &then) {
    return wanted.empty() ? then : then.empty() ? wanted : wanted + "," + then;
  };
  theme.font(first(look.font, own.font).c_str());
  theme.mono_font(first(look.fixed_font, own.fixed).c_str());
  if (look.clear_text) return use_clear_text(theme);
  for (std::size_t i = 0; i < kTexts.size(); ++i) {
    const auto &texts = own.texts[i];
    if (std::ranges::find(texts, kNone) != texts.end()) theme.clear_color(kTexts[i]);
    else theme.color(kTexts[i], texts[RELIEF_LIGHT], static_cast<int>(texts[RELIEF_DARK]), static_cast<int>(texts[RELIEF_OLED]));
  }
}

void use_shape(const Look &look) {
  const std::string &style = look.style, &corners = look.corners;
  static std::optional<Look> in_use;
  if (std::getenv("NTK_THEME")) return;
  if (in_use && style == in_use->style && corners == in_use->corners && look.font == in_use->font && look.fixed_font == in_use->fixed_font &&
      look.clear_text == in_use->clear_text)
    return;
  in_use = look;
  N_Theme *theme = nullptr;
  if (!style.empty() && style != kOwnStyle) {
    std::string trouble;
    theme = N_Theme::named(style.c_str(), &trouble);
    if (!theme) std::fprintf(stderr, "The style \"%s\" can't be used: %s\n", style.c_str(), trouble.c_str());
  }
  if (!theme) theme = &ours();
  use_corners(*theme, corners);
  use_letters(*theme, look);
  N_Theme::use(theme);
}

}  // namespace

void use_look(const Look &look) {
  click_on_presses();  // all programs of the desktop come here, and nobody else
  if (!std::getenv("NTK_RELIEF_THEME"))
    for (const auto &[name, value] : kThemes)
      if (name == look.theme && N_Relief::theme() != value) N_Relief::theme(value);
  static std::string accent_in_use;
  if (look.accent != accent_in_use)
    for (const auto &[name, value] : kAccents)
      if (name == look.accent) {
        accent_in_use = look.accent;
        N_Relief::accent(value);
      }
  if (const auto rgb = read_rgb(look.accent); rgb && look.accent != accent_in_use) {
    accent_in_use = look.accent;
    N_Relief::accent(*rgb);
  }
  use_shape(look);
}

void use_icons(const std::string &theme) {
  static std::string in_use;
  if (std::getenv("NTK_ICON_THEME") || theme == in_use) return;
  in_use = theme;
  N_Icon::theme(theme.empty() ? nullptr : theme.c_str());
  Ntk::redraw();
}

void round_window(N_Window &window, int radius, Height height) {
  if (!window.shown()) return;
  // In real pixels: NTK's are larger on a scaled screen.
  const double scale = Ntk::screen_scale(window.screen_num());
  const auto pixels = [scale](int units) { return static_cast<int>(std::lround(units * scale)); };
  const int wide = pixels(window.w()), high = pixels(window.h());
  const int round = std::clamp(pixels(radius), 0, std::min(wide, high) / 2);
  const Window id = n_xid(&window);
  const std::array<long, 2> look{round, static_cast<long>(height)};  // Xlib wants longs for 32 bits
  XChangeProperty(n_display, id, XInternAtom(n_display, "_NEXO_LOOK", False), XA_CARDINAL, 32,
                  PropModeReplace, reinterpret_cast<const unsigned char *>(look.data()),
                  static_cast<int>(look.size()));
  if (round == 0 || composited()) {
    XShapeCombineMask(n_display, id, ShapeBounding, 0, 0, None, ShapeSet);
    return;
  }
  std::vector<XRectangle> rects = rounded(wide, high, round);
  XShapeCombineRectangles(n_display, id, ShapeBounding, 0, 0, rects.data(), static_cast<int>(rects.size()),
                          ShapeSet, Unsorted);
}

double corner_of(double height) {
  const N_Part_Style &key = N_Theme::current().style(N_PART_KEY);
  if (key.drawing == N_Part_Style::BEVEL) return 0;
  const double own = key.drawing == N_Part_Style::FLAT && key.radius >= 0 ? key.radius : N_Relief::radius(RELIEF_RADIUS_KEY);
  return std::min(own, height / 2);
}

void round_off(int x, int y, int w, int h, int radius, unsigned colour) {
  const double r = std::min({radius, w / 2, h / 2});
  n_color(colour);
  for (const int right : {0, 1})
    for (const int below : {0, 1}) {
      // NTK's paths count from the middle of a pixel, and we from its edge.
      constexpr double kHalf = 0.5;
      const double corner_x = (right ? x + w : x) - kHalf, corner_y = (below ? y + h : y) - kHalf;
      const double to_x = right ? -1 : 1, to_y = below ? -1 : 1;
      constexpr int kSteps = 12;
      n_begin_complex_polygon();
      // One pixel over the edges, or a line of what was there is left.
      n_vertex(corner_x - to_x, corner_y - to_y);
      n_vertex(corner_x - to_x, corner_y + to_y * r);
      for (int i = 0; i <= kSteps; ++i) {
        const double angle = std::numbers::pi / 2 * i / kSteps;
        n_vertex(corner_x + to_x * r * (1 - std::cos(angle)), corner_y + to_y * r * (1 - std::sin(angle)));
      }
      n_vertex(corner_x + to_x * r, corner_y - to_y);
      n_end_complex_polygon();
    }
}

}  // namespace nde
