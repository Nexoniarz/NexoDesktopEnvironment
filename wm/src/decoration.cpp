// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "decoration.hpp"

#include <pango/pangocairo.h>
#include <reliefui_tokens.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <numbers>
#include <string_view>
#include <utility>

namespace nexowm {

namespace {

// Sizes in ReliefUI units (pixels at scale 1) that the tokens don't name.
constexpr double kTitleHeight = 34;
constexpr double kGrabWidth = 6;
constexpr double kCorner = 18;
constexpr double kGlyph = 9;
constexpr double kGlyphStroke = 1.5;
constexpr double kIcon = 18;
constexpr double kNoticeWidth = 420;
constexpr std::uint32_t kPressedShade = 0x30000000;  // over a flat key

struct GObjectDeleter {
  void operator()(PangoLayout *p) const noexcept { g_object_unref(p); }
};
struct FontDeleter {
  void operator()(PangoFontDescription *p) const noexcept { pango_font_description_free(p); }
};
using Layout = std::unique_ptr<PangoLayout, GObjectDeleter>;

void set_color(cairo_t *cr, std::uint32_t argb) {
  constexpr double kMax = 255.0;
  cairo_set_source_rgba(cr, ((argb >> 16) & 0xFF) / kMax, ((argb >> 8) & 0xFF) / kMax,
                        (argb & 0xFF) / kMax, ((argb >> 24) & 0xFF) / kMax);
}

void round_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
  constexpr double kQuarter = std::numbers::pi / 2;
  r = std::min({r, w / 2, h / 2});
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - r, y + r, r, -kQuarter, 0);
  cairo_arc(cr, x + w - r, y + h - r, r, 0, kQuarter);
  cairo_arc(cr, x + r, y + h - r, r, kQuarter, 2 * kQuarter);
  cairo_arc(cr, x + r, y + r, r, 2 * kQuarter, 3 * kQuarter);
  cairo_close_path(cr);
}

Layout make_layout(cairo_t *cr, const Style &s, const std::string &text, double size,
                   PangoWeight weight) {
  Layout layout(pango_cairo_create_layout(cr));
  const std::unique_ptr<PangoFontDescription, FontDeleter> font(pango_font_description_new());
  pango_font_description_set_family(font.get(), s.font.c_str());
  pango_font_description_set_weight(font.get(), weight);
  pango_font_description_set_absolute_size(font.get(), size * s.scale * PANGO_SCALE);
  pango_layout_set_font_description(layout.get(), font.get());
  pango_layout_set_text(layout.get(), text.data(), static_cast<int>(text.size()));
  return layout;
}

Size layout_size(const Layout &layout) {
  Size size;
  pango_layout_get_pixel_size(layout.get(), &size.w, &size.h);
  return size;
}

// Text on one line, cut with "…" at `width`, centred in `height`.
void draw_line(cairo_t *cr, const Layout &layout, double x, double y, int width, int height) {
  if (width <= 0) return;
  pango_layout_set_single_paragraph_mode(layout.get(), TRUE);
  pango_layout_set_ellipsize(layout.get(), PANGO_ELLIPSIZE_END);
  pango_layout_set_width(layout.get(), width * PANGO_SCALE);
  cairo_move_to(cr, x, y + (height - layout_size(layout).h) / 2.0);
  pango_cairo_show_layout(cr, layout.get());
}

// The name of a sandbox in a small outlined tag. Returns its width.
int draw_tag(cairo_t *cr, const Style &s, const std::string &text, int right, int y, int height,
             int max_width) {
  const Layout layout = make_layout(cr, s, text, RF_FONT_SIZE_XS, PANGO_WEIGHT_SEMIBOLD);
  const int pad = s.px(7);
  const int text_width = std::min(layout_size(layout).w, max_width - 2 * pad);
  if (text_width <= 0) return 0;
  const int w = text_width + 2 * pad, h = s.px(18);
  const double line = std::max(1.0, s.scale);
  const double top = y + (height - h) / 2;
  round_rect(cr, right - w + line / 2, top + line / 2, w - line, h - line, h / 2.0);
  set_color(cr, s.colors.warning);
  cairo_set_line_width(cr, line);
  cairo_stroke(cr);
  draw_line(cr, layout, right - w + pad, top, text_width, h);
  return w;
}

void draw_glyph(cairo_t *cr, const Style &s, Button button, bool maximized, double cx,
                double cy) {
  const double r = kGlyph * s.scale / 2;
  cairo_set_line_width(cr, kGlyphStroke * s.scale);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  switch (button) {
    case Button::Minimize:
      cairo_move_to(cr, cx - r, cy);
      cairo_line_to(cr, cx + r, cy);
      break;
    case Button::Maximize:
      if (maximized) {
        const double o = r * 0.55;
        cairo_rectangle(cr, cx - r, cy - r + o, 2 * r - o, 2 * r - o);
        cairo_move_to(cr, cx - r + o, cy - r);
        cairo_line_to(cr, cx + r, cy - r);
        cairo_line_to(cr, cx + r, cy + r - o);
      } else {
        cairo_rectangle(cr, cx - r, cy - r, 2 * r, 2 * r);
      }
      break;
    case Button::Close:
      cairo_move_to(cr, cx - r, cy - r);
      cairo_line_to(cr, cx + r, cy + r);
      cairo_move_to(cr, cx + r, cy - r);
      cairo_line_to(cr, cx - r, cy + r);
      break;
    case Button::None: return;
  }
  cairo_stroke(cr);
}

// Light and shade on the edges of a key, two pixels wide, as in the 1990s.
void draw_bevel(cairo_t *cr, const Style &s, const Rect &r, bool sunk) {
  const Style::Palette &c = s.colors;
  const double line = std::max(1.0, s.scale);
  // The left and top edges in one colour, the right and bottom ones in another.
  const auto edges = [&](double in, std::uint32_t above, std::uint32_t below) {
    const double x = r.x + in, y = r.y + in, w = r.w - 2 * in, h = r.h - 2 * in;
    set_color(cr, above);
    cairo_rectangle(cr, x, y, w - line, line);
    cairo_rectangle(cr, x, y + line, line, h - 2 * line);
    cairo_fill(cr);
    set_color(cr, below);
    cairo_rectangle(cr, x, y + h - line, w, line);
    cairo_rectangle(cr, x + w - line, y, line, h - line);
    cairo_fill(cr);
  };
  set_color(cr, c.key);
  cairo_rectangle(cr, r.x, r.y, r.w, r.h);
  cairo_fill(cr);
  if (sunk) {
    edges(0, c.key_lip, c.key_highlight);
    edges(line, c.key_edge, c.key);
  } else {
    edges(0, c.key_highlight, c.key_edge);
    edges(line, c.key, c.key_lip);
  }
}

// A quiet key: flat at rest, up under the pointer, sunk into its lip when
// pressed. The desktop's style may have flat keys, which only get a ground, or
// ones with light and shade, which are always up.
void draw_button(cairo_t *cr, const Style &s, const FrameLook &look, const ButtonPlace &place) {
  const bool pressed = look.pressed == place.button && look.hover == place.button;
  const bool raised = look.hover == place.button &&
                      (look.pressed == Button::None || look.pressed == place.button);
  const bool danger = place.button == Button::Close;
  if (s.key_drawing == KeyDrawing::Bevel) {
    draw_bevel(cr, s, place.rect, pressed);
    set_color(cr, look.active ? s.colors.text : s.colors.text_muted);
    const double sunk = pressed ? s.scale : 0;
    return draw_glyph(cr, s, place.button, look.maximized, place.rect.x + place.rect.w / 2.0 + sunk,
                      place.rect.y + place.rect.h / 2.0 + sunk);
  }
  const bool flat = s.key_drawing == KeyDrawing::Flat;
  const double lip = flat ? 0 : s.px(RF_COMPACT_LIP);
  const Rect &r = place.rect;
  const double face_height = r.h - lip;
  double top = r.y;
  std::uint32_t glyph = look.active ? s.colors.text : s.colors.text_muted;

  if (raised) {
    const double radius = s.key_radius;
    if (pressed) {
      top += lip;
    } else if (!flat) {
      set_color(cr, danger ? s.colors.danger_lip : s.colors.key_lip);
      round_rect(cr, r.x, r.y + lip, r.w, face_height, radius);
      cairo_fill(cr);
    }
    set_color(cr, danger ? s.colors.danger : s.colors.key);
    round_rect(cr, r.x, top, r.w, face_height, radius);
    cairo_fill(cr);
    if (flat && pressed) {  // no lip to sink into
      set_color(cr, kPressedShade);
      round_rect(cr, r.x, top, r.w, face_height, radius);
      cairo_fill(cr);
    }
    if (!danger && !flat) {
      const double line = std::max(1.0, s.scale);
      set_color(cr, s.colors.key_edge);
      cairo_set_line_width(cr, line);
      round_rect(cr, r.x + line / 2, top + line / 2, r.w - line, face_height - line, radius);
      cairo_stroke(cr);
    }
    glyph = danger ? RF_OLED_ACCENT_BLUE_ON : s.colors.text;  // white on the danger colour
  }
  set_color(cr, glyph);
  draw_glyph(cr, s, place.button, look.maximized, r.x + r.w / 2.0, top + face_height / 2);
}

void draw_led(cairo_t *cr, double cx, double cy, double size, std::uint32_t color) {
  set_color(cr, color);
  cairo_arc(cr, cx, cy, size / 2, 0, 2 * std::numbers::pi);
  cairo_fill(cr);
}

// The program's picture, or its light if it has none. Returns its width.
int draw_sign(cairo_t *cr, const Style &s, const Icon &icon, double x, double middle, bool quiet, std::uint32_t light) {
  const int led = s.px(RF_LED_SIZE);
  if (!icon) {
    draw_led(cr, x + led / 2.0, middle, led, light);
    return led;
  }
  constexpr double kQuiet = 0.55;
  const double top = std::round(middle - s.icon / 2.0);
  cairo_set_source_surface(cr, icon.get(), x, top);
  cairo_paint_with_alpha(cr, quiet ? kQuiet : 1);
  return s.icon;
}

// A floating plane: the switcher and the notice.
void draw_panel(cairo_t *cr, const Style &s, Size size) {
  set_color(cr, s.colors.plane);
  cairo_paint(cr);
  const double line = std::max(1.0, s.scale);
  set_color(cr, s.colors.line_active);
  cairo_set_line_width(cr, line);
  round_rect(cr, line / 2, line / 2, size.w - line, size.h - line, s.radius);
  cairo_stroke(cr);
}

}  // namespace

int Style::px(double units) const {
  return std::max(1, static_cast<int>(std::lround(units * scale)));
}

Style make_style(const Config &config, double scale) {
  Style s;
  s.scale = scale;
  s.font = config.font;
  s.title_height = s.px(kTitleHeight);
  s.button = s.px(RF_COMPACT_CONTROL_SM);
  // px() gives no less than 1, but corners can be square.
  s.radius = config.window_radius > 0 ? s.px(config.window_radius) : 0;
  s.key_radius = config.key_radius > 0 ? s.px(config.key_radius) : 0;
  s.key_drawing = config.key_drawing;
  s.border = s.px(1);
  s.grab_width = s.px(kGrabWidth);
  s.icon = s.px(kIcon);
  s.corner = s.px(kCorner);
  s.row = s.px(RF_COMFORTABLE_CONTROL);

  Style::Palette &c = s.colors;
  c.warning = RF_STATUS_WARNING;
  c.danger = RF_STATUS_DANGER;
  c.danger_lip = RF_STATUS_DANGER_LIP;

// The token header has one set of names per theme; this picks a set.
#define NEXOWM_PALETTE(T)                                                                  \
  c.plane = RF_##T##_PLANE_FACE;                                                           \
  c.line = RF_##T##_PLANE_LINE;                                                            \
  c.line_active = RF_##T##_TEXT_MUTED;                                                     \
  c.hover = RF_##T##_SURFACE_HOVER;                                                        \
  c.key = RF_##T##_KEY_HOVER;                                                              \
  c.key_edge = RF_##T##_KEY_EDGE;                                                          \
  c.key_lip = RF_##T##_KEY_LIP;                                                            \
  c.key_highlight = RF_##T##_KEY_HIGHLIGHT;                                                \
  c.text = RF_##T##_TEXT_PRIMARY;                                                          \
  c.text_muted = RF_##T##_TEXT_MUTED;                                                      \
  c.led_off = RF_##T##_LED_OFF;                                                            \
  switch (config.accent) {                                                                 \
    case Accent::Mono: c.accent = RF_##T##_ACCENT_MONO; c.accent_on = RF_##T##_ACCENT_MONO_ON; break; \
    case Accent::Blue: c.accent = RF_##T##_ACCENT_BLUE; c.accent_on = RF_##T##_ACCENT_BLUE_ON; break; \
    case Accent::Signal: c.accent = RF_##T##_ACCENT_SIGNAL; c.accent_on = RF_##T##_ACCENT_SIGNAL_ON; break; \
    case Accent::Green: c.accent = RF_##T##_ACCENT_GREEN; c.accent_on = RF_##T##_ACCENT_GREEN_ON; break; \
    case Accent::Violet: c.accent = RF_##T##_ACCENT_VIOLET; c.accent_on = RF_##T##_ACCENT_VIOLET_ON; break; \
    case Accent::Rose: c.accent = RF_##T##_ACCENT_ROSE; c.accent_on = RF_##T##_ACCENT_ROSE_ON; break; \
  }
  switch (config.theme) {
    case ThemeName::Oled: NEXOWM_PALETTE(OLED) break;
    case ThemeName::Dark: NEXOWM_PALETTE(DARK) break;
    case ThemeName::Light: NEXOWM_PALETTE(LIGHT) break;
  }
#undef NEXOWM_PALETTE
  const std::array<std::pair<std::string_view, std::uint32_t *>, 14> parts{
      {{"plane", &c.plane}, {"line", &c.line}, {"hover", &c.hover}, {"key", &c.key}, {"key-edge", &c.key_edge},
       {"key-lip", &c.key_lip}, {"key-highlight", &c.key_highlight}, {"text", &c.text}, {"text-muted", &c.text_muted}, {"text-muted", &c.line_active},
       {"led-off", &c.led_off}, {"accent", &c.accent}, {"on-accent", &c.accent_on}, {"danger", &c.danger}}};
  for (const auto &[name, color] : parts)
    if (const auto it = config.colors.find(name); it != config.colors.end()) *color = it->second;
  return s;
}

Icon make_icon(int w, int h, const std::vector<std::uint32_t> &argb, int side) {
  if (w <= 0 || h <= 0 || side <= 0 || argb.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) return nullptr;
  const Icon whole(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h), SurfaceDeleter());
  if (cairo_surface_status(whole.get()) != CAIRO_STATUS_SUCCESS) return nullptr;
  cairo_surface_flush(whole.get());
  unsigned char *row = cairo_image_surface_get_data(whole.get());
  const int stride = cairo_image_surface_get_stride(whole.get());
  bool visible = false;
  for (int y = 0; y < h; ++y, row += stride)
    for (int x = 0; x < w; ++x) {
      const std::uint32_t p = argb[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)];
      const std::uint32_t alpha = p >> 24;
      visible = visible || alpha != 0;
      const auto times_alpha = [alpha](std::uint32_t c) { return ((c & 0xFF) * alpha + 127) / 255; };
      const std::uint32_t out = alpha << 24 | times_alpha(p >> 16) << 16 | times_alpha(p >> 8) << 8 | times_alpha(p);
      std::memcpy(row + static_cast<std::size_t>(x) * sizeof out, &out, sizeof out);
    }
  cairo_surface_mark_dirty(whole.get());
  if (!visible) return nullptr;
  Icon icon(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side), SurfaceDeleter());
  cairo_t *cr = cairo_create(icon.get());
  const double scale = static_cast<double>(side) / std::max(w, h);
  cairo_translate(cr, (side - w * scale) / 2, (side - h * scale) / 2);
  cairo_scale(cr, scale, scale);
  cairo_set_source_surface(cr, whole.get(), 0, 0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
  cairo_paint(cr);
  const bool good = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
  cairo_destroy(cr);
  return good ? icon : nullptr;
}

std::vector<ButtonPlace> button_places(const Style &s, const FrameLook &look) {
  std::vector<ButtonPlace> places;
  const int gap = s.px(4);
  const int y = (s.title_height - s.button) / 2;
  int x = look.width - y - s.button;
  const auto add = [&](Button b) {
    if (x < s.radius) return;  // a very narrow window keeps the close button only
    places.push_back({b, {x, y, s.button, s.button}});
    x -= s.button + gap;
  };
  add(Button::Close);
  if (look.can_maximize) add(Button::Maximize);
  if (look.can_minimize) add(Button::Minimize);
  return places;
}

Button button_at(const Style &s, const FrameLook &look, int x, int y) {
  for (const ButtonPlace &p : button_places(s, look))
    if (p.rect.contains(x, y)) return p.button;
  return Button::None;
}

std::uint32_t edge_colour(const Style &s, const FrameLook &look) {
  return look.active && look.rounded ? s.colors.line_active : s.colors.line;
}

void draw_edges(cairo_t *cr, const Style &s, const FrameLook &look) {
  const double line = s.border, top = s.title_height, below = look.height - top;
  set_color(cr, edge_colour(s, look));
  cairo_rectangle(cr, 0, top, line, below);
  cairo_rectangle(cr, look.width - line, top, line, below);
  cairo_rectangle(cr, 0, look.height - line, look.width, line);
  cairo_fill(cr);
}

void draw_title_bar(cairo_t *cr, const Style &s, const FrameLook &look) {
  const double line = s.border;
  set_color(cr, s.colors.plane);
  cairo_paint(cr);

  if (look.rounded) {
    set_color(cr, edge_colour(s, look));
    cairo_set_line_width(cr, line);
    // Taller than the bar, so only the top corners are round.
    round_rect(cr, line / 2, line / 2, look.width - line, s.title_height + 2.0 * s.radius,
               s.radius);
    cairo_stroke(cr);
  } else {
    set_color(cr, s.colors.line);
    cairo_rectangle(cr, 0, s.title_height - line, look.width, line);
    cairo_fill(cr);
  }

  const std::vector<ButtonPlace> places = button_places(s, look);
  for (const ButtonPlace &p : places) draw_button(cr, s, look, p);

  const int pad = s.px(RF_COMPACT_PAD);
  const std::uint32_t light =
      look.urgent ? s.colors.warning : look.active ? s.colors.accent : s.colors.led_off;
  const int sign = draw_sign(cr, s, look.icon, pad, s.title_height / 2.0, !look.active && !look.urgent, light);
  if (look.icon && look.urgent) {  // the light says so where there is no picture
    const int led = s.px(RF_LED_SIZE);
    draw_led(cr, pad + sign - led / 4.0, s.title_height / 2.0 - sign / 2.0 + led / 4.0, led, light);
  }

  int right = (places.empty() ? look.width : places.back().rect.x) - s.px(10);
  const int left = pad + sign + s.px(10);
  if (!look.sandbox.empty() && right > left)
    right -= draw_tag(cr, s, look.sandbox, right, 0, s.title_height, (right - left) / 2) + s.px(10);

  const Layout title = make_layout(cr, s, look.title, RF_FONT_SIZE_SM, PANGO_WEIGHT_SEMIBOLD);
  set_color(cr, look.active ? s.colors.text : s.colors.text_muted);
  draw_line(cr, title, left, 0, right - left, s.title_height);
}

Size switcher_size(const Style &s, std::size_t rows) {
  const int pad = s.px(8);
  return {s.px(460), static_cast<int>(rows) * s.row + 2 * pad};
}

void draw_switcher(cairo_t *cr, const Style &s, const std::vector<SwitcherRow> &rows,
                   std::size_t selected) {
  const Size size = switcher_size(s, rows.size());
  draw_panel(cr, s, size);
  const int pad = s.px(8), inner = s.px(RF_COMPACT_PAD);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const int y = pad + static_cast<int>(i) * s.row;
    const bool current = i == selected;
    if (current) {
      set_color(cr, s.colors.accent);
      round_rect(cr, pad, y, size.w - 2 * pad, s.row, s.radius);
      cairo_fill(cr);
    }
    const std::uint32_t text = current             ? s.colors.accent_on
                               : rows[i].minimized ? s.colors.text_muted
                                                   : s.colors.text;
    draw_sign(cr, s, rows[i].icon, pad + inner, y + s.row / 2.0, rows[i].minimized,
              rows[i].minimized ? s.colors.led_off : text);
    const int left = pad + inner + s.icon + s.px(10);  // the texts are below each other
    int right = size.w - pad - inner;
    if (!rows[i].sandbox.empty())
      right -= draw_tag(cr, s, rows[i].sandbox, right, y, s.row, (right - left) / 2) + s.px(10);
    const Layout title = make_layout(cr, s, rows[i].title, RF_COMFORTABLE_FONT_SIZE,
                                     PANGO_WEIGHT_MEDIUM);
    set_color(cr, text);
    draw_line(cr, title, left, y, right - left, s.row);
  }
}

namespace {

constexpr double kMenuPad = 6, kMenuGap = 9, kMenuMark = 26, kMenuKeysGap = 28;

int menu_row(const Style &s) { return s.px(RF_COMPACT_CONTROL); }

}  // namespace

Size menu_size(cairo_t *cr, const Style &s, const std::vector<MenuEntry> &entries) {
  Size size{0, 2 * s.px(kMenuPad)};
  for (const MenuEntry &entry : entries) {
    const int label = layout_size(make_layout(cr, s, entry.label, RF_COMFORTABLE_FONT_SIZE, PANGO_WEIGHT_MEDIUM)).w;
    const int keys = entry.keys.empty() ? 0 : s.px(kMenuKeysGap) + layout_size(make_layout(cr, s, entry.keys, RF_FONT_SIZE_SM, PANGO_WEIGHT_NORMAL)).w;
    size.w = std::max(size.w, label + keys);
    size.h += menu_row(s) + (entry.gap ? s.px(kMenuGap) : 0);
  }
  size.w += s.px(kMenuMark) + s.px(RF_COMPACT_PAD) + 2 * s.px(kMenuPad);
  return size;
}

std::optional<std::size_t> menu_entry_at(const Style &s, const std::vector<MenuEntry> &entries, int y) {
  int top = s.px(kMenuPad);
  for (std::size_t i = 0; i < entries.size(); ++i) {
    if (entries[i].gap) top += s.px(kMenuGap);
    if (y >= top && y < top + menu_row(s)) return entries[i].enabled ? std::optional(i) : std::nullopt;
    top += menu_row(s);
  }
  return std::nullopt;
}

void draw_menu(cairo_t *cr, const Style &s, Size size, const std::vector<MenuEntry> &entries,
               std::optional<std::size_t> selected) {
  draw_panel(cr, s, size);
  const int pad = s.px(kMenuPad), row = menu_row(s), left = pad + s.px(kMenuMark), right = size.w - pad - s.px(RF_COMPACT_PAD);
  int top = pad;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const MenuEntry &entry = entries[i];
    if (entry.gap) {
      set_color(cr, s.colors.line);
      cairo_rectangle(cr, pad, top + s.px(kMenuGap) / 2, size.w - 2 * pad, s.px(1));
      cairo_fill(cr);
      top += s.px(kMenuGap);
    }
    const bool current = selected == i;
    if (current) {
      set_color(cr, s.colors.accent);
      round_rect(cr, pad, top, size.w - 2 * pad, row, s.key_radius);
      cairo_fill(cr);
    }
    const std::uint32_t text = current ? s.colors.accent_on : entry.enabled ? s.colors.text : s.colors.text_muted;
    if (entry.checked) draw_led(cr, pad + s.px(kMenuMark) / 2.0, top + row / 2.0, s.px(RF_LED_SIZE), current ? text : s.colors.accent);
    set_color(cr, text);
    draw_line(cr, make_layout(cr, s, entry.label, RF_COMFORTABLE_FONT_SIZE, PANGO_WEIGHT_MEDIUM), left, top, right - left, row);
    if (!entry.keys.empty()) {
      const Layout keys = make_layout(cr, s, entry.keys, RF_FONT_SIZE_SM, PANGO_WEIGHT_NORMAL);
      const int width = layout_size(keys).w;
      set_color(cr, current ? s.colors.accent_on : s.colors.text_muted);
      draw_line(cr, keys, right - width, top, width, row);
    }
    top += row;
  }
}

namespace {

struct NoticeText {
  Layout title, body;
  Size title_size, body_size;
};

NoticeText layout_notice(cairo_t *cr, const Style &s, const std::string &title,
                         const std::string &body) {
  NoticeText t{make_layout(cr, s, title, RF_FONT_SIZE_LG, PANGO_WEIGHT_SEMIBOLD),
               make_layout(cr, s, body, RF_FONT_SIZE_SM, PANGO_WEIGHT_NORMAL), {}, {}};
  for (PangoLayout *layout : {t.title.get(), t.body.get()}) {
    pango_layout_set_width(layout, (s.px(kNoticeWidth) - 2 * s.px(RF_COMFORTABLE_PAD)) * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
  }
  t.title_size = layout_size(t.title);
  t.body_size = layout_size(t.body);
  return t;
}

}  // namespace

Size notice_size(cairo_t *cr, const Style &s, const std::string &title, const std::string &body) {
  const NoticeText t = layout_notice(cr, s, title, body);
  return {s.px(kNoticeWidth),
          t.title_size.h + t.body_size.h + s.px(8) + 2 * s.px(RF_COMFORTABLE_PAD)};
}

void draw_notice(cairo_t *cr, const Style &s, Size size, const std::string &title,
                 const std::string &body) {
  draw_panel(cr, s, size);
  const NoticeText t = layout_notice(cr, s, title, body);
  const int pad = s.px(RF_COMFORTABLE_PAD);
  const double led = s.px(RF_LED_SIZE + 2);
  draw_led(cr, pad / 2.0 + 1, pad + t.title_size.h / 2.0, led, s.colors.warning);
  set_color(cr, s.colors.text);
  cairo_move_to(cr, pad, pad);
  pango_cairo_show_layout(cr, t.title.get());
  cairo_move_to(cr, pad, pad + t.title_size.h + s.px(8));
  pango_cairo_show_layout(cr, t.body.get());
}

namespace {

// How far a round corner goes in, this many rows from the edge.
int corner_inset(int radius, int row) {
  const double dy = radius - row - 0.5;  // from the corner's centre to the row's middle
  return radius - static_cast<int>(std::lround(std::sqrt(radius * radius - dy * dy)));
}

}  // namespace

std::vector<Rect> corner_line(int radius, int width, bool right) {
  std::vector<Rect> rects;
  for (int row = 0; row < radius; ++row) {
    const int from = corner_inset(radius, row);
    const int inside = row < width ? radius : width + corner_inset(radius - width, row - width);
    const int length = std::max(1, inside - from);
    rects.push_back({right ? radius - from - length : from, radius - 1 - row, length, 1});
  }
  return rects;
}

std::vector<Rect> rounded(int w, int h, int radius, Corners corners) {
  std::vector<Rect> rects;
  const bool all = corners == Corners::All;
  const int r = std::min({radius, w / 2, all ? h / 2 : h});
  for (int row = 0; row < r; ++row) {
    const int inset = corner_inset(r, row);
    rects.push_back({inset, row, w - 2 * inset, 1});
    if (all) rects.push_back({inset, h - 1 - row, w - 2 * inset, 1});
  }
  const int middle = h - (all ? 2 * r : r);
  if (middle > 0) rects.push_back({0, r, w, middle});
  return rects;
}

}  // namespace nexowm
