// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "style_picker.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/n_draw.H>

#include "backdrop.hpp"
#include "i18n.hpp"

namespace nde {

namespace {

constexpr int kEdge = 16, kGap = 8, kLine = 28;
constexpr int kColumns = 4;
constexpr int kPictureWidth = 104, kPictureHeight = 68;
constexpr int kSwatches = static_cast<int>(kHues.size());
constexpr int kInner = kColumns * kPictureWidth + (kColumns - 1) * kGap;
constexpr int kSwatch = (kInner - (kSwatches - 1) * kGap) / kSwatches;
constexpr int kRows = (static_cast<int>(kPatterns.size()) + kColumns - 1) / kColumns;
constexpr int kPicturesHeight = kRows * (kPictureHeight + kGap);

std::string pattern_label(Pattern pattern) {
  switch (pattern) {
    case Pattern::Plain: return _("Plain");
    case Pattern::Waves: return _("Waves");
    case Pattern::Ribbons: return _("Ribbons");
    case Pattern::Rings: return _("Rings");
    case Pattern::Triangles: return _("Triangles");
    case Pattern::Hexagons: return _("Hexagons");
    case Pattern::Flowers: return _("Flowers");
    case Pattern::Confetti: return _("Confetti");
  }
  return {};
}

// A choice that shows itself; the chosen one has a frame.
class Choice : public N_Button {
 public:
  Choice(int x, int y, int w, int h, const std::string &name, std::function<bool()> chosen,
         std::function<void(int, int, int, int)> paint)
      : N_Button(x, y, w, h), chosen_(std::move(chosen)), paint_(std::move(paint)) {
    copy_tooltip(name.c_str());
  }

 protected:
  void draw() override {
    constexpr int kFrame = 3;
    const bool lit = chosen_() || (Ntk::focus() == this && N_Relief::focus_visible());
    n_rectf(x(), y(), w(), h(),
            lit ? N_Relief::color(RELIEF_TEXT)
                : N_Relief::color(Ntk::belowmouse() == this ? RELIEF_TEXT_MUTED : RELIEF_KEY));
    n_rectf(x() + 2, y() + 2, w() - 4, h() - 4, N_Relief::color(RELIEF_KEY));
    paint_(x() + kFrame, y() + kFrame, w() - 2 * kFrame, h() - 2 * kFrame);
  }
  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE) redraw();
    return N_Button::handle(event);
  }

 private:
  std::function<bool()> chosen_;
  std::function<void(int, int, int, int)> paint_;
};

void add_heading(const std::string &text, int y) {
  auto *heading = new N_Box(kEdge, y, kInner, kLine);
  heading->copy_label(text.c_str());
  heading->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  heading->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
}

}  // namespace

std::string hue_label(Hue hue) {
  switch (hue) {
    case Hue::Plain: return _("No colour");
    case Hue::Blue: return _("Blue");
    case Hue::Green: return _("Green");
    case Hue::Amber: return _("Amber");
    case Hue::Orange: return _("Orange");
    case Hue::Red: return _("Red");
    case Hue::Rose: return _("Rose");
    case Hue::Violet: return _("Violet");
  }
  return {};
}

StylePicker::StylePicker(StartSettings &settings, std::function<void()> changed)
    : N_Popover(kInner + 2 * kEdge, 2 * kEdge + 2 * kLine + kPicturesHeight + kGap + kSwatch),
      settings_(settings), changed_(std::move(changed)) {
  int y = kEdge;
  add_heading(_("Pattern"), y);
  y += kLine;
  for (int i = 0; i < static_cast<int>(kPatterns.size()); ++i) {
    const Pattern pattern = kPatterns[static_cast<std::size_t>(i)].first;
    auto *choice = new Choice(
        kEdge + i % kColumns * (kPictureWidth + kGap), y + i / kColumns * (kPictureHeight + kGap),
        kPictureWidth, kPictureHeight, pattern_label(pattern),
        [this, pattern] { return settings_.pattern == pattern; },
        [this, pattern](int px, int py, int pw, int ph) {
          draw_pattern(pattern, settings_.background, px, py, pw, ph);
        });
    choice->on([this, pattern] {
      settings_.pattern = pattern;
      redraw();
      changed_();
    });
  }
  y += kPicturesHeight + kGap;
  add_heading(_("Colour"), y);
  y += kLine;
  for (int i = 0; i < kSwatches; ++i) {
    const Hue hue = kHues[static_cast<std::size_t>(i)].hue;
    auto *choice = new Choice(
        kEdge + i * (kSwatch + kGap), y, kSwatch, kSwatch, hue_label(hue),
        [this, hue] { return settings_.background == hue; },
        [hue](int px, int py, int pw, int ph) {
          n_rectf(px, py, pw, ph,
                  hue == Hue::Plain ? N_Relief::color(RELIEF_GROUND)
                                   : static_cast<N_Color>(info(hue).rgb << 8));
        });
    choice->on([this, hue] {
      settings_.background = hue;
      redraw();
      changed_();
    });
  }
  end();
}

}  // namespace nde
