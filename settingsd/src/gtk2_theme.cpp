// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "gtk2_theme.hpp"

#include <NTK/N_PNG_Image.H>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <system_error>
#include <vector>

#include "gtk_shape.hpp"
#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

struct Box {
  double left, top, right, bottom;
};

// A picture with see-through parts, drawn with smooth edges.
class Picture {
 public:
  Picture(int width, int height) : width_(width), height_(height), pixels_(static_cast<std::size_t>(width * height * kDepth)) {}

  void fill(unsigned colour) {
    each([](double, double) { return 1.0; }, colour);
  }
  void round(Box box, double radius, unsigned colour) {
    radius = std::min({radius, (box.right - box.left) / 2, (box.bottom - box.top) / 2});
    each([=](double x, double y) {
      // How far outside of the box, whose corners are circles.
      const double dx = std::max({box.left + radius - x, x - (box.right - radius), 0.0});
      const double dy = std::max({box.top + radius - y, y - (box.bottom - radius), 0.0});
      const double inside = std::min({x - box.left, box.right - x, y - box.top, box.bottom - y});
      return dx > 0 && dy > 0 ? radius - std::hypot(dx, dy) + kHalf : inside + kHalf;
    }, colour);
  }
  void line(double x1, double y1, double x2, double y2, double thick, unsigned colour) {
    each([=](double x, double y) {
      const double along = std::clamp(((x - x1) * (x2 - x1) + (y - y1) * (y2 - y1)) / ((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1)), 0.0, 1.0);
      return thick / 2 - std::hypot(x - (x1 + along * (x2 - x1)), y - (y1 + along * (y2 - y1))) + kHalf;
    }, colour);
  }
  bool save(const fs::path &file) const { return n_write_png(file.c_str(), pixels_.data(), width_, height_, kDepth) == 0; }

 private:
  static constexpr int kDepth = 4;     // red, green, blue, how solid
  static constexpr double kHalf = 0.5;  // of a pixel, whose middle is looked at

  template <class Cover>
  void each(Cover cover, unsigned colour) {
    for (int y = 0; y < height_; ++y)
      for (int x = 0; x < width_; ++x) {
        const double over = std::clamp(cover(x + kHalf, y + kHalf), 0.0, 1.0);
        if (over > 0) blend(&pixels_[static_cast<std::size_t>((y * width_ + x) * kDepth)], over, colour);
      }
  }
  static void blend(unsigned char *pixel, double over, unsigned colour) {
    constexpr double kFull = 255;
    const double under = pixel[3] / kFull * (1 - over), sum = over + under;
    for (unsigned part = 0; part < 3; ++part) {
      const double ours = (colour >> (16 - 8 * part)) & 0xFFU;
      pixel[part] = static_cast<unsigned char>(std::lround((ours * over + pixel[part] * under) / sum));
    }
    pixel[3] = static_cast<unsigned char>(std::lround(sum * kFull));
  }

  int width_, height_;
  std::vector<unsigned char> pixels_;
};

constexpr int kSide = 32;       // of the pictures that are stretched
constexpr int kIndicator = 16;  // a check mark's box
constexpr int kTrack = 8;       // how thick the ground of a slider is
constexpr int kKnob = 18;
constexpr int kBar = 12;        // a scroll bar

struct Colours {
  unsigned ground, well, key, hover, pressed, edge, field_edge, text, quiet, accent, on_accent;
};

class Theme {
 public:
  Theme(fs::path folder, const Roles &r, const GtkShape &key, const GtkShape &field)
      : folder_(std::move(folder)), key_(std::min(key.radius, kRoundest)), field_(std::min(field.radius, kRoundest)),
        small_(N_Relief::radius(RELIEF_RADIUS_SMALL)), check_(check_radius()), key_line_(key.width), field_line_(field.width),
        bevel_(key.bevel),
        c_{r[RELIEF_GROUND], field.face, key.face, key.hover, key.press, mixed(r[RELIEF_GROUND], r[RELIEF_TEXT], kEdge), field.edge,
           r[RELIEF_TEXT], r[RELIEF_TEXT_SECONDARY], r[RELIEF_ACCENT], r[RELIEF_ON_ACCENT]},
        key_edge_(key.edge), light_(r[RELIEF_KEY_HIGHLIGHT]), shade_(r[RELIEF_KEY_LIP]), dark_(r[RELIEF_KEY_EDGE]) {}

  bool write(const std::string &colours) {
    std::error_code error;
    fs::create_directories(folder_, error);
    keys();
    entries();
    indicators();
    tracks();
    tabs();
    return ok_ && write_file(folder_ / "gtkrc", colours + rules_);
  }

 private:
  static constexpr double kEdge = 0.2;  // of the way from the ground to the text
  static constexpr int kRoundest = 12;  // two of these corners have to fit into a key

  void save(const Picture &picture, const char *name) { ok_ = picture.save(folder_ / (std::string(name) + ".png")) && ok_; }

  // A round box with a line around it.
  static void plate(Picture &picture, Box box, double radius, unsigned colour, unsigned edge, double thick = 1) {
    picture.round(box, radius, edge);
    picture.round({box.left + thick, box.top + thick, box.right - thick, box.bottom - thick}, std::max(radius - thick, 0.0), colour);
  }
  void plate(const char *name, int radius, unsigned colour, unsigned edge) {
    Picture picture(kSide, kSide);
    plate(picture, {0, 0, kSide, kSide}, radius, colour, edge);
    save(picture, name);
  }

  // Two lines of light and shade on the edges, as in the 1990s.
  void bevel(Picture &picture, unsigned colour, bool sunk) const {
    constexpr double kEnd = kSide;
    picture.round({0, 0, kEnd, kEnd}, 0, sunk ? light_ : dark_);
    picture.round({0, 0, kEnd - 1, kEnd - 1}, 0, sunk ? shade_ : light_);
    picture.round({1, 1, kEnd - 1, kEnd - 1}, 0, sunk ? colour : shade_);
    picture.round({1, 1, kEnd - 2, kEnd - 2}, 0, sunk ? dark_ : colour);
    picture.round({2, 2, kEnd - 2, kEnd - 2}, 0, colour);
  }
  void key_face(const char *name, unsigned colour, bool pressed) {
    Picture picture(kSide, kSide);
    if (bevel_) bevel(picture, colour, pressed);
    else plate(picture, {0, 0, kSide, kSide}, key_, colour, key_edge_, key_line_);
    save(picture, name);
  }

  // One part of the pixmap engine's list: when to use which picture.
  static std::string image(const std::string &when, const char *name, int border, bool whole = true) {
    const std::string b = std::to_string(border);
    return "    image {\n      " + when + "\n" +
           (whole ? "      file = \"" + std::string(name) + ".png\"\n      border = { " + b + ", " + b + ", " + b + ", " + b +
                        " }\n      stretch = TRUE\n"
                  : "      overlay_file = \"" + std::string(name) + ".png\"\n      overlay_stretch = FALSE\n") +
           "    }\n";
  }
  void style(const char *name, const std::string &options, const std::string &images, const std::string &users) {
    rules_ += std::string("style \"") + name + "\"\n{\n" + options + "  engine \"pixmap\" {\n" + images + "  }\n}\n" + users;
  }

  void keys() {
    key_face("key", c_.key, false);
    key_face("key-hover", c_.hover, false);
    key_face("key-pressed", c_.pressed, true);
    plate("key-off", key_, c_.ground, mixed(c_.ground, c_.edge, 0.6));
    plate("chosen", small_, c_.accent, c_.accent);
    Picture nothing(1, 1);
    save(nothing, "nothing");
    const int b = key_ + 2;
    const std::string key = "function = BOX\n      state = ";
    const std::string images = image(key + "INSENSITIVE", "key-off", b) + image(key + "PRELIGHT\n      shadow = OUT", "key-hover", b) +
                               image(key + "PRELIGHT\n      shadow = IN", "key-pressed", b) + image(key + "ACTIVE", "key-pressed", b) +
                               image(key + "NORMAL\n      shadow = IN", "key-pressed", b) + image(key + "NORMAL", "key", b);
    const std::string no_default = "  GtkButton::default-border = { 0, 0, 0, 0 }\n  GtkButton::child-displacement-x = 0\n"
                                   "  GtkButton::child-displacement-y = 0\n  GtkWidget::focus-line-width = 1\n  xthickness = 4\n  ythickness = 4\n";
    // The frame around the key that Enter presses isn't shown: it has the space only sometimes.
    style("nde-round-key", no_default, image("function = BOX\n      detail = \"buttondefault\"", "nothing", 0) + images,
          "class \"GtkButton\" style \"nde-round-key\"\nclass \"GtkOptionMenu\" style \"nde-round-key\"\n");
    // What stays in, as our own keys do it.
    plate("key-on", key_, c_.accent, c_.accent);
    plate("key-on-hover", key_, mixed(c_.key, c_.accent, 0.45), c_.accent);
    plate("key-on-off", key_, mixed(c_.ground, c_.accent, 0.3), c_.edge);
    style("nde-stays-in", "", image(key + "INSENSITIVE\n      shadow = IN", "key-on-off", b) + image(key + "PRELIGHT\n      shadow = IN", "key-on-hover", b) +
              image(key + "ACTIVE", "key-on", b) + image(key + "NORMAL\n      shadow = IN", "key-on", b) + images,
          "class \"GtkToggleButton\" style \"nde-stays-in\"\n");
    const int s = small_ + 1;
    style("nde-round-item", "", image("function = BOX\n      detail = \"menuitem\"\n      state = PRELIGHT", "chosen", s),
          "widget_class \"*<GtkMenuItem>*\" style \"nde-round-item\"\n");
    // Only a line below the menus, which is the end of them.
    style("nde-flat-bar", "  xthickness = 2\n  ythickness = 2\n",
          image("function = BOX\n      detail = \"menubar\"", "nothing", 0) + image("function = BOX\n      detail = \"toolbar\"", "nothing", 0),
          "class \"GtkMenuBar\" style \"nde-flat-bar\"\nclass \"GtkToolbar\" style \"nde-flat-bar\"\n");
  }

  void entries() {
    // The field has a window of its own, so what is around the corners is in the picture.
    const auto field = [this](const char *name, unsigned colour, unsigned edge, double thick) {
      Picture picture(kSide, kSide);
      picture.fill(c_.ground);
      if (bevel_) bevel(picture, colour, true);
      else plate(picture, {0, 0, kSide, kSide}, field_, colour, edge, thick);
      save(picture, name);
    };
    field("field", c_.well, c_.field_edge, field_line_);
    field("field-focus", c_.well, c_.accent, 2);
    field("field-off", c_.ground, mixed(c_.ground, c_.edge, 0.6), 1);
    const int b = field_ + 2;
    const std::string shadow = "function = SHADOW\n      detail = \"entry\"\n      state = ";
    // With interior-focus off GTK draws the focus over the whole field.
    style("nde-round-field", "  xthickness = 6\n  ythickness = 5\n  GtkWidget::interior-focus = 0\n  GtkWidget::focus-line-width = 0\n",
          image(shadow + "INSENSITIVE", "field-off", b) + image(shadow + "NORMAL", "field", b) +
              image("function = FOCUS\n      detail = \"entry\"", "field-focus", b),
          "class \"GtkEntry\" style \"nde-round-field\"\n");
    // The two keys of a number field are only their arrows.
    Picture end(kSide, kSide);  // the field goes on below them
    end.fill(c_.ground);
    if (bevel_) bevel(end, c_.well, true);
    else plate(end, {-kSide, 0, kSide, kSide}, field_, c_.well, c_.field_edge, field_line_);
    save(end, "field-end");
    std::string images = image("function = BOX\n      detail = \"spinbutton\"", "field-end", b);
    for (const char *part : {"spinbutton_up", "spinbutton_down"})
      images += image(std::string("function = BOX\n      detail = \"") + part + "\"", "nothing", 0);
    style("nde-number", "", images, "class \"GtkSpinButton\" style \"nde-number\"\n");
  }

  void indicators() {
    constexpr double kThick = 2;
    const auto draw = [this](const char *name, bool round, int state, bool off) {  // 0: out, 1: on, 2: neither
      Picture p(kIndicator, kIndicator);
      const double radius = round ? kIndicator / 2.0 : check_;
      const unsigned on = off ? c_.quiet : c_.accent;
      plate(p, {1, 1, kIndicator - 1, kIndicator - 1}, radius, state != 0 ? on : off ? c_.ground : c_.well, state != 0 ? on : c_.quiet);
      const unsigned mark = off ? c_.ground : c_.on_accent;
      if (state == 1 && round) p.round({5, 5, 11, 11}, 3, mark);
      if (state == 1 && !round) {
        p.line(4.5, 8.2, 7, 10.7, kThick, mark);
        p.line(7, 10.7, 11.5, 5.5, kThick, mark);
      }
      if (state == 2) p.line(5, 8, 11, 8, kThick, mark);
      save(p, name);
    };
    struct Kind {
      const char *function, *name;
      bool round;
    };
    std::string images;
    for (const Kind &kind : {Kind{"CHECK", "check", false}, Kind{"OPTION", "option", true}}) {
      struct State {
        const char *shadow, *name;
        int state;
      };
      for (const State &state : {State{"OUT", "", 0}, State{"IN", "-on", 1}, State{"ETCHED_IN", "-half", 2}})
        for (const bool off : {true, false}) {  // the first that fits is used
          const std::string name = std::string(kind.name) + state.name + (off ? "-off" : "");
          draw(name.c_str(), kind.round, state.state, off);
          images += image(std::string("function = ") + kind.function + "\n      shadow = " + state.shadow +
                              (off ? "\n      state = INSENSITIVE" : ""), name.c_str(), 0, false);
        }
    }
    const std::string size = std::to_string(kIndicator);
    // Lists show them too.
    style("nde-indicators", "  GtkCheckButton::indicator-size = " + size + "\n  GtkCheckMenuItem::indicator-size = " + size +
          "\n  GtkTreeView::indicator-size = " + size + "\n",
          "    image {\n      function = FLAT_BOX\n      detail = \"checkbutton\"\n      file = \"nothing.png\"\n      stretch = TRUE\n    }\n" + images,
          "class \"GtkCheckButton\" style \"nde-indicators\"\nclass \"GtkCheckMenuItem\" style \"nde-indicators\"\n"
          "class \"GtkTreeView\" style \"nde-indicators\"\n");
  }

  void tracks() {
    constexpr int kEnd = kBar / 2;
    const auto pill = [this](const char *name, int width, int height, Box box, unsigned colour) {
      Picture p(width, height);
      p.round(box, kSide, colour);
      save(p, name);
    };
    const Box inner{2, 2, kBar - 2, kSide - 2}, across{2, 2, kSide - 2, kBar - 2};
    const unsigned slider = mixed(c_.ground, c_.text, 0.35);
    pill("scroll-v", kBar, kSide, inner, slider);
    pill("scroll-h", kSide, kBar, across, slider);
    pill("scroll-v-hover", kBar, kSide, inner, c_.quiet);
    pill("scroll-h-hover", kSide, kBar, across, c_.quiet);
    std::string images = image("function = BOX\n      detail = \"trough\"", "nothing", 0);
    for (const char *way : {"VERTICAL", "HORIZONTAL"}) {
      const std::string name = *way == 'V' ? "scroll-v" : "scroll-h", when = std::string("function = SLIDER\n      orientation = ") + way;
      for (const char *state : {"PRELIGHT", "ACTIVE"}) images += image(when + "\n      state = " + state, (name + "-hover").c_str(), kEnd - 1);
      images += image(when, name.c_str(), kEnd - 1);
    }
    style("nde-scroll", "  GtkRange::slider-width = " + std::to_string(kBar) +
          "\n  GtkRange::trough-border = 0\n  GtkScrollbar::min-slider-length = 32\n  GtkScrollbar::has-backward-stepper = 0\n"
          "  GtkScrollbar::has-forward-stepper = 0\n", images, "class \"GtkScrollbar\" style \"nde-scroll\"\n");

    // In the middle of the space that the knob needs.
    constexpr double kFrom = (kKnob - kTrack / 2.0) / 2, kTo = kFrom + kTrack / 2.0;
    pill("track-h", kSide, kKnob, {0, kFrom, kSide, kTo}, c_.edge);
    pill("track-v", kKnob, kSide, {kFrom, 0, kTo, kSide}, c_.edge);
    for (const bool hover : {false, true}) {
      Picture p(kKnob, kKnob);
      plate(p, {1, 1, kKnob - 1, kKnob - 1}, kKnob, hover ? c_.accent : c_.key, c_.accent, 3);
      save(p, hover ? "knob-hover" : "knob");
    }
    const std::string knob = "function = SLIDER", trough = "function = BOX\n      detail = \"trough\"\n      orientation = ";
    const std::string size = std::to_string(kKnob);
    style("nde-scale", "  GtkRange::slider-width = " + size + "\n  GtkScale::slider-length = " + size + "\n  GtkRange::trough-border = 0\n"
          "  GtkWidget::interior-focus = 1\n",
          image(trough + "HORIZONTAL", "track-h", kTrack) + image(trough + "VERTICAL", "track-v", kTrack) +
              image(knob + "\n      state = PRELIGHT", "knob-hover", 0) + image(knob + "\n      state = ACTIVE", "knob-hover", 0) + image(knob, "knob", 0),
          "class \"GtkScale\" style \"nde-scale\"\n");

    // Not half circles: a short piece of a bar would lose its ends.
    constexpr int kEndOfBar = 4;
    plate("progress", kEndOfBar, c_.well, c_.edge);
    plate("progress-bar", kEndOfBar, c_.accent, c_.accent);
    style("nde-round-progress", "  xthickness = 0\n  ythickness = 0\n",
          image("function = BOX\n      detail = \"trough\"", "progress", kEndOfBar) + image("function = BOX\n      detail = \"bar\"", "progress-bar", kEndOfBar),
          "class \"GtkProgressBar\" style \"nde-round-progress\"\n");
  }

  void tabs() {
    std::string images;
    struct Side {
      const char *gap, *name;  // where the page is, seen from the tab
      double left, top, right, bottom;
    };
    constexpr double kOut = 16;  // so far beyond the picture are the corners that aren't round
    for (const Side &side : {Side{"BOTTOM", "tab-top", 0, 0, 0, kOut}, Side{"TOP", "tab-bottom", 0, -kOut, 0, 0},
                             Side{"RIGHT", "tab-left", 0, 0, kOut, 0}, Side{"LEFT", "tab-right", -kOut, 0, 0, 0}}) {
      const Box box{side.left, side.top, kSide + side.right, kSide + side.bottom};
      const std::string other = std::string(side.name) + "-other", when = std::string("function = EXTENSION\n      gap_side = ") + side.gap;
      Picture shown(kSide, kSide), behind(kSide, kSide);
      plate(shown, box, small_, c_.ground, c_.edge);
      behind.round({box.left + 1, box.top + 1, box.right - 1, box.bottom - 1}, small_, mixed(c_.ground, c_.edge, 0.4));
      save(shown, side.name);
      save(behind, other.c_str());
      // GTK calls the others "active".
      images += image(when + "\n      state = ACTIVE", other.c_str(), small_ + 1) + image(when, side.name, small_ + 1);
    }
    plate("frame", small_, c_.ground, c_.edge);
    plate("page", 0, c_.ground, c_.edge);
    Picture ground(1, 1);
    ground.fill(c_.ground);
    save(ground, "ground");
    // The line around a page is open where its tab is.
    for (const char *side : {"TOP", "BOTTOM", "LEFT", "RIGHT"})
      images += image(std::string("function = BOX_GAP\n      gap_side = ") + side +
                          "\n      gap_file = \"ground.png\"\n      gap_border = { 0, 0, 0, 0 }", "page", 1);
    style("nde-tabs", "", images + image("function = BOX\n      detail = \"notebook\"", "page", 1), "class \"GtkNotebook\" style \"nde-tabs\"\n");
    std::string frames;
    for (const char *shadow : {"IN", "OUT", "ETCHED_IN", "ETCHED_OUT"})
      frames += image(std::string("function = SHADOW\n      shadow = ") + shadow, "frame", small_ + 1);
    style("nde-frame", "", frames, "class \"GtkFrame\" style \"nde-frame\"\nclass \"GtkScrolledWindow\" style \"nde-frame\"\n"
          "class \"GtkViewport\" style \"nde-frame\"\n");
  }

  const fs::path folder_;
  const int key_, field_, small_, check_;  // corners
  const int key_line_, field_line_;
  const bool bevel_;
  const Colours c_;
  const unsigned key_edge_, light_, shade_, dark_;
  std::string rules_;
  bool ok_ = true;
};

std::string hex(unsigned colour) {
  std::array<char, 8> text{};
  std::snprintf(text.data(), text.size(), "#%06x", colour & 0xFFFFFFU);
  return text.data();
}

// What GTK draws by itself, and the texts.
std::string colours(const Roles &r) {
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
  std::string out = "# ReliefUI, written by nexo-settingsd.\n";
  out += style("nde-default", RELIEF_GROUND, RELIEF_KEY_HOVER) + style("nde-key", RELIEF_KEY, RELIEF_KEY_HOVER);
  out += "style \"nde-menu-item\"\n{\n" + line("bg", "PRELIGHT", r[RELIEF_ACCENT]) + line("fg", "PRELIGHT", r[RELIEF_ON_ACCENT]) +
         line("text", "PRELIGHT", r[RELIEF_ON_ACCENT]) + "}\n";
  out += "style \"nde-progress\"\n{\n" + line("bg", "PRELIGHT", r[RELIEF_ACCENT]) + line("bg", "SELECTED", r[RELIEF_ACCENT]) +
         line("fg", "PRELIGHT", r[RELIEF_ON_ACCENT]) + "}\n";
  out += "style \"nde-tip\"\n{\n" + line("bg", "NORMAL", r[RELIEF_TOOLTIP]) + line("fg", "NORMAL", r[RELIEF_TOOLTIP_TEXT]) + "}\n";
  // The texts of keys that stay in. The text of a check mark is beside it, on the ground.
  out += "style \"nde-on\"\n{\n" + line("fg", "ACTIVE", r[RELIEF_ON_ACCENT]) + "}\nstyle \"nde-beside\"\n{\n" + line("fg", "ACTIVE", r[RELIEF_TEXT]) + "}\n";
  out += "class \"GtkWidget\" style \"nde-default\"\n"
         "widget_class \"*<GtkButton>*\" style \"nde-key\"\n"
         "widget_class \"*<GtkMenuItem>*\" style \"nde-menu-item\"\n"
         "widget_class \"*<GtkToggleButton>*\" style \"nde-on\"\n"
         "widget_class \"*<GtkCheckButton>*\" style \"nde-beside\"\n"
         "class \"GtkProgressBar\" style \"nde-progress\"\n"
         "widget \"gtk-tooltip*\" style \"nde-tip\"\n";
  return out;
}

}  // namespace

bool write_gtk2_theme(const fs::path &folder, const Roles &roles) {
  return Theme(folder, roles, gtk_shape(N_PART_KEY), gtk_shape(N_PART_WELL)).write(colours(roles));
}

}  // namespace nde
