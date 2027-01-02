// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "scheme_dialog.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Color_Chooser.H>
#include <NTK/N_Input.H>
#include <NTK/n_draw.H>

#include <string>

#include "form.hpp"
#include "i18n.hpp"
#include "look.hpp"

namespace nexo {

namespace {

constexpr int kKeyHeight = 36, kPreviewHeight = 150;

class SchemePreview : public N_Box {
 public:
  SchemePreview(int x, int y, int w, int h) : N_Box(x, y, w, h) {}
  void show_scheme(const nde::ColourScheme &scheme) {
    scheme_ = scheme;
    theme_ = theme_of(scheme);
    redraw();
  }

 protected:
  void draw() override {
    if (!theme_) return;
    draw_style(*theme_, base_of(scheme_), x(), y(), w(), h(), scheme_.accent);
    nde::round_off(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), parent()->color());
  }

 private:
  nde::ColourScheme scheme_;
  std::shared_ptr<N_Theme> theme_;
};

// Shows its colour and what it is called, and asks for another one.
class ColourKey : public N_Button {
 public:
  ColourKey(int x, int y, int w, int h) : N_Button(x, y, w, h) {
    on([this] {
      constexpr unsigned kByte = 0xFF;
      auto r = static_cast<uchar>(rgb_ >> 16 & kByte), g = static_cast<uchar>(rgb_ >> 8 & kByte), b = static_cast<uchar>(rgb_ & kByte);
      constexpr int kHex = 2;  // how the numbers are shown first
      if (!n_color_chooser(what_.c_str(), r, g, b, kHex)) return;
      rgb_ = static_cast<unsigned>(r) << 16 | static_cast<unsigned>(g) << 8 | b;
      redraw();
      changed();
    });
  }
  void begin(std::string what, unsigned rgb) {
    what_ = std::move(what);
    rgb_ = rgb;
  }
  unsigned rgb() const { return rgb_; }
  std::function<void()> changed;

 protected:
  void draw() override {
    N_Button::draw();
    constexpr int kInset = 8;
    const int side = h() - 2 * kInset;
    N_Theme::fill_rounded(x() + kInset, y() + kInset, 2 * side, side, nde::corner_of(8), N_Relief::color(RELIEF_LINE));
    N_Theme::fill_rounded(x() + kInset + 1, y() + kInset + 1, 2 * side - 2, side - 2, nde::corner_of(6), static_cast<N_Color>(rgb_ << 8));
    n_font(NTK_COURIER, labelsize());
    n_color(N_Relief::color(RELIEF_TEXT));
    const int left = x() + 2 * kInset + 2 * side;
    n_draw(nde::rgb_text(rgb_).c_str(), left, y(), x() + w() - left, h(), NTK_ALIGN_LEFT);
  }

 private:
  std::string what_;
  unsigned rgb_ = 0;
};

}  // namespace

std::shared_ptr<N_Theme> theme_of(const nde::ColourScheme &scheme) { return std::shared_ptr<N_Theme>(N_Theme::parse(nde::scheme_text(scheme).c_str())); }

std::optional<nde::ColourScheme> ask_scheme(const nde::ColourScheme &from) {
  N_Group::current(nullptr);
  nde::ColourScheme scheme = from;
  nde::Form form(_("Your own colours"), "nexo-settings");
  auto *name = form.add<N_Input>(_("Name"));
  name->value(from.name.c_str());
  auto *preview = new SchemePreview(0, 0, 0, kPreviewHeight);
  struct Row {
    std::string text;
    std::uint32_t nde::ColourScheme::*part;
    ColourKey *key;
  };
  std::vector<Row> rows{{_("Windows"), &nde::ColourScheme::window, nullptr}, {_("Cards, menus and the taskbar"), &nde::ColourScheme::panel, nullptr},
                        {_("Fields and lists"), &nde::ColourScheme::field, nullptr}, {_("Buttons"), &nde::ColourScheme::key, nullptr},
                        {_("Text"), &nde::ColourScheme::text, nullptr}, {_("Accent colour"), &nde::ColourScheme::accent, nullptr}};
  const auto look = [&] {
    for (const Row &row : rows) scheme.*row.part = row.key->rgb();
    preview->show_scheme(scheme);
  };
  for (Row &row : rows) {
    row.key = form.add<ColourKey>(row.text.c_str());
    row.key->size(0, kKeyHeight);
    row.key->begin(row.text, from.*row.part);
    row.key->changed = look;
  }
  form.add_wide(preview);
  form.add_hint("");
  look();
  name->take_focus();
  name->insert_position(name->size(), 0);
  const bool accepted = form.run(_("Save"), [&] {
    scheme.name = name->value();
    if (scheme.name.find_first_not_of(' ') == std::string::npos) {
      form.hint(_("It needs a name."));
      return false;
    }
    if (!scheme.readable()) {
      form.hint(_("The text can't be read on these colours. Make it lighter or darker."));
      return false;
    }
    return true;
  });
  return accepted ? std::optional(scheme) : std::nullopt;
}

}  // namespace nexo
