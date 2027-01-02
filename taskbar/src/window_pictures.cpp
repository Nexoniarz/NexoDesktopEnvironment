// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window_pictures.hpp"

#include <xcb/composite.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace nde {

namespace {

constexpr std::uint8_t kDepth = 32;
constexpr int kMostSide = 32767;       // of a window in X
constexpr int kMostParents = 16;       // from a program's window to the root
constexpr xcb_render_fixed_t kOne = 1 << 16;

// On the server until the end of the scope.
class Pixmap {
 public:
  Pixmap(xcb_connection_t *c, xcb_window_t root, int w, int h) : c_(c), id(xcb_generate_id(c)) {
    xcb_create_pixmap(c, kDepth, id, root, static_cast<std::uint16_t>(w), static_cast<std::uint16_t>(h));
  }
  Pixmap(xcb_connection_t *c, xcb_window_t frame) : c_(c), id(xcb_generate_id(c)) {  // what the frame shows
    ok = !Reply<xcb_generic_error_t>(xcb_request_check(c, xcb_composite_name_window_pixmap_checked(c, frame, id)));
  }
  ~Pixmap() {
    if (ok) xcb_free_pixmap(c_, id);
  }
  Pixmap(const Pixmap &) = delete;
  Pixmap &operator=(const Pixmap &) = delete;

 private:
  xcb_connection_t *c_;

 public:
  const xcb_pixmap_t id;
  bool ok = true;
};

class Picture {
 public:
  Picture(xcb_connection_t *c, xcb_drawable_t of, xcb_render_pictformat_t format) : c_(c), id(xcb_generate_id(c)) {
    xcb_render_create_picture(c, id, of, format, 0, nullptr);
  }
  ~Picture() { xcb_render_free_picture(c_, id); }
  Picture(const Picture &) = delete;
  Picture &operator=(const Picture &) = delete;

 private:
  xcb_connection_t *c_;

 public:
  const xcb_render_picture_t id;
};

// What is drawn from the picture is this many times smaller, and smooth.
void shrink(xcb_connection_t *c, xcb_render_picture_t picture, double across, double down) {
  const auto fixed = [](double v) { return static_cast<xcb_render_fixed_t>(v * kOne); };
  xcb_render_set_picture_transform(c, picture, {fixed(across), 0, 0, 0, fixed(down), 0, 0, 0, kOne});
  constexpr std::string_view kFilter = "bilinear";
  xcb_render_set_picture_filter(c, picture, kFilter.size(), kFilter.data(), 0, nullptr);
}

}  // namespace

WindowPictures::WindowPictures(const X11 &x) : x_(x) {
  if (!x.ok()) return;
  xcb_connection_t *c = x.conn();
  for (xcb_extension_t *extension : {&xcb_composite_id, &xcb_render_id}) {
    const xcb_query_extension_reply_t *there = xcb_get_extension_data(c, extension);
    if (!there || !there->present) return;
  }
  // Names for the pixmaps of windows came with version 0.2 of Composite.
  const Reply<xcb_composite_query_version_reply_t> composite(
      xcb_composite_query_version_reply(c, xcb_composite_query_version(c, 0, 4), nullptr));
  const Reply<xcb_render_query_version_reply_t> render(xcb_render_query_version_reply(c, xcb_render_query_version(c, 0, 11), nullptr));
  const Reply<xcb_render_query_pict_formats_reply_t> formats(
      xcb_render_query_pict_formats_reply(c, xcb_render_query_pict_formats(c), nullptr));
  if (!composite || !render || !formats || (composite->major_version == 0 && composite->minor_version < 2)) return;
  for (auto it = xcb_render_query_pict_formats_formats_iterator(formats.get()); it.rem > 0; xcb_render_pictforminfo_next(&it)) {
    const xcb_render_directformat_t &d = it.data->direct;
    if (it.data->depth == kDepth && d.alpha_mask == 0xFF && d.alpha_shift == 24 && d.red_shift == 16 && d.green_shift == 8 &&
        d.blue_shift == 0)
      argb_ = it.data->id;
  }
  for (auto screen = xcb_render_query_pict_formats_screens_iterator(formats.get()); screen.rem > 0; xcb_render_pictscreen_next(&screen))
    for (auto depth = xcb_render_pictscreen_depths_iterator(screen.data); depth.rem > 0; xcb_render_pictdepth_next(&depth)) {
      const xcb_render_pictvisual_t *visuals = xcb_render_pictdepth_visuals(depth.data);
      for (int i = 0; i < xcb_render_pictdepth_visuals_length(depth.data); ++i) formats_[visuals[i].visual] = visuals[i].format;
    }
  usable_ = argb_ != 0;
}

xcb_window_t WindowPictures::frame_of(xcb_window_t w) const {
  for (int i = 0; i < kMostParents; ++i) {
    const Reply<xcb_query_tree_reply_t> tree(xcb_query_tree_reply(x_.conn(), xcb_query_tree(x_.conn(), w), nullptr));
    if (!tree || tree->parent == XCB_WINDOW_NONE) return XCB_WINDOW_NONE;
    if (tree->parent == x_.root()) return w;
    w = tree->parent;
  }
  return XCB_WINDOW_NONE;
}

IconPixels WindowPictures::take(xcb_window_t w, int most_width, int most_height) const {
  if (!usable_ || most_width <= 0 || most_height <= 0) return {};
  xcb_connection_t *c = x_.conn();
  const xcb_window_t frame = frame_of(w);
  if (frame == XCB_WINDOW_NONE) return {};
  const auto asked_look = xcb_get_window_attributes(c, frame);
  const auto asked_size = xcb_get_geometry(c, w), asked_frame = xcb_get_geometry(c, frame);
  const auto asked_place = xcb_translate_coordinates(c, w, frame, 0, 0);
  const Reply<xcb_get_window_attributes_reply_t> look(xcb_get_window_attributes_reply(c, asked_look, nullptr));
  const Reply<xcb_get_geometry_reply_t> size(xcb_get_geometry_reply(c, asked_size, nullptr));
  const Reply<xcb_get_geometry_reply_t> outer(xcb_get_geometry_reply(c, asked_frame, nullptr));
  const Reply<xcb_translate_coordinates_reply_t> place(xcb_translate_coordinates_reply(c, asked_place, nullptr));
  if (!look || !size || !outer || !place || look->map_state != XCB_MAP_STATE_VIEWABLE) return {};
  const auto format = formats_.find(look->visual);
  if (format == formats_.end() || size->width == 0 || size->height == 0 || size->width > kMostSide || size->height > kMostSide) return {};

  const Pixmap shown(c, frame);
  if (!shown.ok) return {};  // no compositor
  const Picture source(c, shown.id, format->second);
  const int border = outer->border_width;
  return shrunk(source.id, {place->dst_x + border, place->dst_y + border, size->width, size->height}, most_width, most_height);
}

IconPixels WindowPictures::screen(const Tasks::Area &area, int most_width, int most_height) const {
  if (!usable_ || most_width <= 0 || most_height <= 0 || area.w <= 0 || area.h <= 0 || area.w > kMostSide || area.h > kMostSide) return {};
  const xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(x_.conn())).data;
  const auto format = formats_.find(screen->root_visual);
  if (format == formats_.end()) return {};
  const Picture source(x_.conn(), x_.root(), format->second);
  const std::uint32_t with_windows = XCB_SUBWINDOW_MODE_INCLUDE_INFERIORS;
  xcb_render_change_picture(x_.conn(), source.id, XCB_RENDER_CP_SUBWINDOW_MODE, &with_windows);
  return shrunk(source.id, area, most_width, most_height);
}

IconPixels WindowPictures::shrunk(xcb_render_picture_t source, const Tasks::Area &part, int most_width, int most_height) const {
  xcb_connection_t *c = x_.conn();
  const double times = std::max({1.0, static_cast<double>(part.w) / most_width, static_cast<double>(part.h) / most_height});
  const int width = std::max(1, static_cast<int>(part.w / times)), height = std::max(1, static_cast<int>(part.h / times));
  // The filter looks at four pixels, so never more than by half at once.
  int steps = 0;
  while (times / (1 << steps) > 2) ++steps;
  const int first_width = std::min(width << steps, part.w), first_height = std::min(height << steps, part.h);
  const Pixmap a(c, x_.root(), first_width, first_height), b(c, x_.root(), first_width, first_height);
  const Picture in_a(c, a.id, argb_), in_b(c, b.id, argb_);
  const double across = static_cast<double>(part.w) / first_width, down = static_cast<double>(part.h) / first_height;
  // Its place in the source is counted after the transformation.
  shrink(c, source, across, down);
  xcb_render_composite(c, XCB_RENDER_PICT_OP_SRC, source, XCB_RENDER_PICTURE_NONE, in_a.id, static_cast<std::int16_t>(part.x / across),
                       static_cast<std::int16_t>(part.y / down), 0, 0, 0, 0, static_cast<std::uint16_t>(first_width),
                       static_cast<std::uint16_t>(first_height));
  shrink(c, in_a.id, 2, 2);
  shrink(c, in_b.id, 2, 2);
  bool now_in_a = true;
  for (int i = steps - 1; i >= 0; --i, now_in_a = !now_in_a)
    xcb_render_composite(c, XCB_RENDER_PICT_OP_SRC, now_in_a ? in_a.id : in_b.id, XCB_RENDER_PICTURE_NONE, now_in_a ? in_b.id : in_a.id, 0,
                         0, 0, 0, 0, 0, static_cast<std::uint16_t>(std::min(width << i, first_width)),
                         static_cast<std::uint16_t>(std::min(height << i, first_height)));
  return read(now_in_a ? a.id : b.id, width, height);
}

IconPixels WindowPictures::read(xcb_drawable_t from, int width, int height) const {
  xcb_connection_t *c = x_.conn();
  const Reply<xcb_get_image_reply_t> image(xcb_get_image_reply(
      c, xcb_get_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, from, 0, 0, static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height), ~0U),
      nullptr));
  const std::size_t bytes = std::size_t{4} * static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  if (!image || static_cast<std::size_t>(xcb_get_image_data_length(image.get())) < bytes) return {};
  const std::uint8_t *data = xcb_get_image_data(image.get());
  const bool little = xcb_get_setup(c)->image_byte_order == XCB_IMAGE_ORDER_LSB_FIRST;
  IconPixels out{width, height, std::vector<unsigned char>(bytes)};
  for (std::size_t i = 0; i < bytes; i += 4) {
    const std::uint8_t *p = data + i;
    const unsigned alpha = little ? p[3] : p[0];
    const std::uint8_t rgb[3] = {little ? p[2] : p[1], little ? p[1] : p[2], little ? p[0] : p[3]};
    for (std::size_t j = 0; j < 3; ++j)  // the server has them multiplied by the alpha
      out.pixels[i + j] = static_cast<unsigned char>(alpha == 0 ? 0 : std::min(255U, rgb[j] * 255U / alpha));
    out.pixels[i + 3] = static_cast<unsigned char>(alpha);
  }
  return out;
}

void round_corners(IconPixels &picture, double radius) {
  const double r = std::min({radius, picture.width / 2.0, picture.height / 2.0});
  const int side = static_cast<int>(std::ceil(r));
  for (int y = 0; y < side; ++y)
    for (int x = 0; x < side; ++x) {
      const double covered = std::clamp(r + 0.5 - std::hypot(r - x - 0.5, r - y - 0.5), 0.0, 1.0);
      for (const int column : {x, picture.width - 1 - x})
        for (const int row : {y, picture.height - 1 - y}) {
          unsigned char &alpha = picture.pixels[4 * (static_cast<std::size_t>(row) * static_cast<std::size_t>(picture.width) +
                                                     static_cast<std::size_t>(column)) + 3];
          alpha = static_cast<unsigned char>(std::lround(alpha * covered));
        }
    }
}

}  // namespace nde
