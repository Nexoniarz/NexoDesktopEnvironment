// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "performance.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>

#include "look.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace {

constexpr std::size_t kPoints = 61;  // a minute of seconds
constexpr int kListWidth = 270, kNarrowList = 170, kLeastForWide = 640;  // the last one: of the whole page
constexpr int kCard = 68, kGap = 6, kPad = 20, kBar = 18;
constexpr int kTitle = 40, kKeyWidth = 150;

N_Color colour_of(nde::Hue hue) { return static_cast<N_Color>(nde::info(hue).rgb << 8); }

void push(std::deque<double> &values, double value) {
  values.push_back(value);
  while (values.size() > kPoints) values.pop_front();
}

// The newest is at the right edge.
void draw_curve(int x, int y, int w, int h, const std::deque<double> &values, double most, N_Color colour, bool fill, int thick) {
  if (values.size() < 2 || w < 2 || h < 2) return;
  const double step = static_cast<double>(w - 1) / static_cast<double>(kPoints - 1);
  const double start = x + w - 1 - step * static_cast<double>(values.size() - 1);
  const auto height = [&](double value) { return y + h - 1 - std::clamp(value / most, 0.0, 1.0) * (h - 1); };
  if (fill) {
    constexpr float kFaint = 0.22F;
    n_color(n_color_average(colour, N_Relief::color(RELIEF_PLANE), kFaint));
    for (int at = std::max(static_cast<int>(std::ceil(start)), x); at < x + w; ++at) {
      const double place = std::clamp((at - start) / step, 0.0, static_cast<double>(values.size() - 1));
      const auto before = std::min(static_cast<std::size_t>(place), values.size() - 2);
      const double value = std::lerp(values[before], values[before + 1], place - static_cast<double>(before));
      n_yxline(at, static_cast<int>(std::lround(height(value))), y + h - 1);
    }
  }
  n_color(colour);
  n_line_style(NTK_SOLID | NTK_CAP_ROUND | NTK_JOIN_ROUND, thick);
  n_begin_line();
  for (std::size_t i = 0; i < values.size(); ++i) n_vertex(start + step * static_cast<double>(i), height(values[i]));
  n_end_line();
  n_line_style(0);
}

void draw_plot(int x, int y, int w, int h, const Curve &curve, nde::Hue hue, bool grid) {
  const N_Color colour = colour_of(hue), line = N_Relief::color(RELIEF_LINE);
  n_rectf(x, y, w, h, N_Relief::color(RELIEF_PLANE));
  n_push_clip(x, y, w, h);
  if (grid) {
    constexpr int kAcross = 6, kDown = 4;
    for (int i = 1; i < kAcross; ++i) n_rectf(x + w * i / kAcross, y, 1, h, line);
    for (int i = 1; i < kDown; ++i) n_rectf(x, y + h * i / kDown, w, 1, line);
  }
  const double most = curve.most();
  draw_curve(x + 1, y + 1, w - 2, h - 2, curve.values, most, colour, true, grid ? 2 : 1);
  draw_curve(x + 1, y + 1, w - 2, h - 2, curve.others, most, n_color_average(colour, N_Relief::color(RELIEF_TEXT), 0.5F), false, 1);
  n_pop_clip();
  n_color(n_color_average(colour, line, 0.5F));
  n_rect(x, y, w, h);
}

void draw_words(const std::string &text, int x, int y, int w, int h, Relief_Type type, Relief_Role role, bool right = false) {
  const Relief_Type_Style style = N_Relief::type(type);
  constexpr int kBold = 600;
  n_font(style.weight >= kBold ? NTK_HELVETICA_BOLD : NTK_HELVETICA, style.size);
  n_color(N_Relief::color(role));
  n_draw(nde::shortened(text, w).c_str(), x, y, w, h, static_cast<N_Align>((right ? NTK_ALIGN_RIGHT : NTK_ALIGN_LEFT) | NTK_ALIGN_INSIDE), nullptr, 0);
}

std::string gibibytes(std::uint64_t part, std::uint64_t all) {
  return nde::size_text(part) + " / " + nde::size_text(all);
}

}  // namespace

std::string percent_text(double share) { return std::to_string(std::lround(share * 100)) + "%"; }

std::string rate_text(double bytes) {
  // TRANSLATORS: so much in a second, such as "3.2 MiB/s"
  return nde::format(_("%s/s"), nde::size_text(static_cast<std::uint64_t>(std::max(bytes, 0.0))));
}

double Curve::most() const {
  if (!rate) return 1;
  constexpr double kLeast = 64 * 1024;
  double top = 0, out = kLeast;
  for (const auto &list : {values, others})
    for (const double value : list) top = std::max(top, value);
  while (out < top) out *= 2;
  return out;
}

class Performance::PartCard : public N_Widget {
 public:
  PartCard(int x, int y, int w, Performance &owner, std::size_t index) : N_Widget(x, y, w, kCard), owner_(owner), index_(index) {}

 protected:
  void draw() override {
    if (index_ >= owner_.parts_.size()) return;
    const Part &part = owner_.parts_[index_];
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const double radius = N_Relief::radius(RELIEF_RADIUS_KEY);
    if (part.id == owner_.chosen_) N_Theme::fill_rounded(x(), y(), w(), h(), radius, N_Relief::color(RELIEF_CHOSEN));
    else if (Ntk::belowmouse() == this) N_Theme::fill_rounded(x(), y(), w(), h(), radius, N_Relief::color(RELIEF_HOVER));
    constexpr int kInset = 10, kLine = 22, kLeastForPlot = 220;
    const int kPlot = w() < kLeastForPlot ? 0 : 70;  // the words need the room first
    constexpr int kStripe = 4;
    if (kPlot > 0) draw_plot(x() + kInset, y() + kInset, kPlot, h() - 2 * kInset, part.curves[0], part.hue, false);
    else N_Theme::fill_rounded(x() + kInset, y() + kInset + 4, kStripe, h() - 2 * kInset - 8, nde::corner_of(kStripe), colour_of(part.hue));
    const int before = kPlot > 0 ? kPlot : kStripe;
    const int left = x() + 2 * kInset + before, room = w() - 3 * kInset - before;
    draw_words(part.title, left, y() + kInset + 2, room, kLine, RELIEF_TYPE_STRONG, RELIEF_TEXT);
    draw_words(part.brief, left, y() + kInset + kLine + 2, room, kLine, RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY);
  }
  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE) {
      redraw();
      return 1;
    }
    if (event == NTK_PUSH) {
      owner_.choose(index_);
      return 1;
    }
    return N_Widget::handle(event);
  }

 private:
  Performance &owner_;
  std::size_t index_;
};

class Performance::Detail : public N_Widget {
 public:
  explicit Detail(Performance &owner) : N_Widget(0, 0, 10, 10), owner_(owner) {}

 protected:
  void draw() override {
    n_push_clip(x(), y(), w(), h());
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const auto it = std::ranges::find(owner_.parts_, owner_.chosen_, &Part::id);
    if (it != owner_.parts_.end()) draw_part(*it);
    n_pop_clip();
  }

 private:
  void draw_part(const Part &part) const {
    constexpr int kLabel = 20, kFact = 50, kFactWidth = 150, kLeastFact = 90, kLeast = 40;
    const int left = x() + kPad, width = w() - 2 * kPad;
    const Relief_Type_Style title = N_Relief::type(RELIEF_TYPE_2XL);
    n_font(NTK_HELVETICA_BOLD, title.size);
    const int titled = std::min(static_cast<int>(std::ceil(n_width(part.title.c_str()))) + kGap, width);
    draw_words(part.title, left, y() + 4, titled, kTitle, RELIEF_TYPE_2XL, RELIEF_TEXT);
    const int beside = width - titled - kPad - (owner_.has_each() ? kKeyWidth + kGap : 0);
    if (beside > 2 * kPad) draw_words(part.name, left + titled + kPad, y() + 4, beside, kTitle, RELIEF_TYPE_BODY, RELIEF_TEXT_SECONDARY, true);
    // The figures get at most half of the height: rather narrower ones than more rows.
    const int most_rows = std::max((h() - kTitle) / 2 / kFact, 1);
    const int wanted = (static_cast<int>(part.facts.size()) + most_rows - 1) / most_rows;
    const int across = std::clamp(wanted, std::max(width / kFactWidth, 1), std::max(width / kLeastFact, 1));
    const int fact_rows = (static_cast<int>(part.facts.size()) + across - 1) / across;
    const int facts = y() + h() - kPad / 2 - fact_rows * kFact;
    int at = y() + kTitle + kGap;
    const int room = facts - at - kGap;
    const bool each = owner_.each_ && part.each.size() > 1;
    const int count = each ? 1 : static_cast<int>(part.curves.size());
    // The first gets twice the room of the others.
    const int unit = std::max((room - count * (2 * kLabel + kGap)) / (count + 1), kLeast / 2);
    for (int i = 0; i < count; ++i) {
      const Curve &curve = part.curves[static_cast<std::size_t>(i)];
      const int height = i == 0 ? 2 * unit : unit;
      draw_words(each ? _("Use of each processor") : curve.title, left, at, width * 2 / 3, kLabel, RELIEF_TYPE_CAPTION, RELIEF_TEXT_SECONDARY);
      draw_words(curve.rate ? rate_text(curve.most()) : "100%", left + width / 2, at, width - width / 2, kLabel, RELIEF_TYPE_CAPTION, RELIEF_TEXT_SECONDARY, true);
      at += kLabel;
      if (each) draw_each(part, left, at, width, height);
      else draw_plot(left, at, width, height, curve, part.hue, true);
      at += height;
      draw_words(_("The last minute"), left, at, width * 2 / 3, kLabel, RELIEF_TYPE_CAPTION, RELIEF_TEXT_SECONDARY);
      draw_words("0", left + width / 2, at, width - width / 2, kLabel, RELIEF_TYPE_CAPTION, RELIEF_TEXT_SECONDARY, true);
      at += kLabel + kGap;
    }
    for (std::size_t i = 0; i < part.facts.size(); ++i) {
      const int column = static_cast<int>(i) % across, row = static_cast<int>(i) / across;
      const int fx = left + column * (width / across), fy = facts + row * kFact;
      draw_words(part.facts[i].first, fx, fy, width / across - kGap, kLabel, RELIEF_TYPE_CAPTION, RELIEF_TEXT_SECONDARY);
      draw_words(part.facts[i].second, fx, fy + kLabel - 2, width / across - kGap, kLabel + 6, RELIEF_TYPE_LG, RELIEF_TEXT);
    }
  }

  static void draw_each(const Part &part, int x, int y, int w, int h) {
    const int count = static_cast<int>(part.each.size());
    // As close to twice as wide as high as it gets.
    int across = 1;
    while (across < count && w * ((count + across - 1) / across) > 2 * h * across) ++across;
    const int down = (count + across - 1) / across;
    for (int i = 0; i < count; ++i) {
      const int left = x + w * (i % across) / across, top = y + h * (i / across) / down;
      const int right = x + w * (i % across + 1) / across, bottom = y + h * (i / across + 1) / down;
      draw_plot(left, top, right - left - 4, bottom - top - 4, part.each[static_cast<std::size_t>(i)], part.hue, false);
    }
  }

  Performance &owner_;
};

Performance::Performance(int x, int y, int w, int h, bool each, std::function<void(bool)> each_changed)
    : N_Group(x, y, w, h), each_(each) {
  list_ = new N_Scroll(x, y, kListWidth, h);
  list_->type(N_Scroll::VERTICAL);
  list_->box(NTK_FLAT_BOX);
  list_->color(N_Relief::color(RELIEF_PLANE));
  list_->end();
  detail_ = new Detail(*this);
  each_key_ = new N_Button(0, 0, 10, 10);
  each_key_->type(NTK_TOGGLE_BUTTON);
  each_key_->copy_label(_("Each processor"));
  each_key_->value(each_);
  each_key_->visible_focus(0);
  each_key_->on([this, each_changed = std::move(each_changed)] {
    each_ = each_key_->value() != 0;
    each_changed(each_);
    detail_->redraw();
  });
  end();
  resizable(nullptr);
  place();
}

bool Performance::has_each() const { return chosen_ == "processor" && !parts_.empty() && parts_[0].each.size() > 1; }

void Performance::place() {
  constexpr int kKeyHeight = 32;
  const int list = w() < kLeastForWide ? kNarrowList : kListWidth;
  // Not yposition(), which counts from the first card: the gap above it would be added each time.
  const int all = kGap + static_cast<int>(cards_.size()) * (kCard + kGap);
  const int scrolled = cards_.empty() ? 0 : std::clamp(list_->y() + kGap - cards_[0]->y(), 0, std::max(all - h(), 0));
  list_->resize(x(), y(), list, h());
  for (std::size_t i = 0; i < cards_.size(); ++i)
    cards_[i]->resize(x() + kGap, y() + kGap + static_cast<int>(i) * (kCard + kGap) - scrolled, list - kGap - kBar, kCard);
  const bool many = has_each();
  detail_->resize(x() + list, y(), w() - list, h());
  each_key_->resize(x() + w() - kPad - kKeyWidth, y() + 4 + (kTitle - kKeyHeight) / 2, kKeyWidth, kKeyHeight);
  if (many) each_key_->show();
  else each_key_->hide();
}

void Performance::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  place();
  redraw();
}

void Performance::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
  draw_children();
  if (each_key_->visible()) draw_child(*each_key_);  // it lies on the detail, which is drawn more often
}

Part &Performance::part(const std::string &id) {
  touched_.push_back(id);
  const auto it = std::ranges::find(parts_, id, &Part::id);
  if (it != parts_.end()) return *it;
  parts_.emplace_back().id = id;
  return parts_.back();
}

void Performance::choose(std::size_t index) {
  if (index >= parts_.size()) return;
  chosen_ = parts_[index].id;
  place();
  redraw();
}

void Performance::step(int by) {
  const auto it = std::ranges::find(parts_, chosen_, &Part::id);
  const auto at = it == parts_.end() ? 0 : it - parts_.begin();
  choose(static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(at + by, 0, std::max<std::ptrdiff_t>(std::ssize(parts_) - 1, 0))));
}

void Performance::add_processor(const Now &now) {
  Part &cpu = part("processor");
  const Snapshot &s = now.snapshot;
  cpu.title = _("Processor");
  cpu.name = hardware_.processor;
  cpu.curves.resize(1);
  cpu.curves[0].title = _("Use");
  push(cpu.curves[0].values, now.processor);
  cpu.each.resize(now.processors.size());
  for (std::size_t i = 0; i < cpu.each.size(); ++i) push(cpu.each[i].values, now.processors[i]);
  constexpr double kThousand = 1000;
  std::array<char, 32> speed{};
  if (s.megahertz > 0) std::snprintf(speed.data(), speed.size(), "%.2f GHz", s.megahertz / kThousand);
  cpu.brief = percent_text(now.processor) + (s.megahertz > 0 ? "  " + std::string(speed.data()) : "");
  int threads = 0;
  for (const Running &r : now.processes) threads += r.process.threads;
  cpu.facts = {{_("Use"), percent_text(now.processor)}};
  if (s.megahertz > 0) cpu.facts.emplace_back(_("Speed"), speed.data());
  if (s.degrees) cpu.facts.emplace_back(_("Temperature"), nde::format(_("%d °C"), static_cast<int>(std::lround(*s.degrees))));
  cpu.facts.emplace_back(_("Processes"), std::to_string(now.processes.size()));
  cpu.facts.emplace_back(_("Threads"), std::to_string(threads));
  if (!now.processors.empty()) cpu.facts.emplace_back(_("Logical processors"), std::to_string(now.processors.size()));
  if (s.up > 0) cpu.facts.emplace_back(_("Time since the start"), duration_text(s.up));
}

void Performance::add_memory(const Now &now) {
  Part &memory = part("memory");
  const Snapshot &s = now.snapshot;
  const std::uint64_t used = s.memory - std::min(s.available, s.memory);
  const double share = s.memory > 0 ? static_cast<double>(used) / static_cast<double>(s.memory) : 0;
  memory.title = _("Memory");
  memory.name = nde::size_text(s.memory);
  memory.hue = nde::Hue::Violet;
  memory.curves.resize(1);
  memory.curves[0].title = _("Memory in use");
  push(memory.curves[0].values, share);
  memory.brief = percent_text(share) + "  " + nde::size_text(used);
  memory.facts = {{_("In use"), nde::size_text(used)}, {_("Available"), nde::size_text(s.available)}, {_("Files kept in it"), nde::size_text(s.cached)}};
  if (s.swap > 0) memory.facts.emplace_back(_("Swapped out"), gibibytes(s.swap - std::min(s.swap_free, s.swap), s.swap));
}

void Performance::add(const Now &now) {
  touched_.clear();
  add_processor(now);
  add_memory(now);
  int number = 0;
  for (const DriveUse &use : now.drives) {
    Part &drive = part("drive " + use.drive.id);
    drive.title = nde::format(_("Drive %d"), ++number);
    drive.name = nde::printable(use.drive.name) + "  " + use.drive.id;
    drive.hue = nde::Hue::Green;
    drive.brief = percent_text(use.busy);
    drive.curves.resize(2);
    drive.curves[0].title = _("Time it is busy");
    push(drive.curves[0].values, use.busy);
    drive.curves[1].title = _("Reading, and writing as a thin line");
    drive.curves[1].rate = true;
    push(drive.curves[1].values, use.read);
    push(drive.curves[1].others, use.written);
    drive.facts = {{_("Time it is busy"), percent_text(use.busy)}, {_("Reading"), rate_text(use.read)}, {_("Writing"), rate_text(use.written)},
                   {_("Size"), nde::size_text(use.drive.size)}};
  }
  for (const LinkUse &use : now.links) {
    Part &link = part("link " + use.id);
    link.title = _("Network");
    link.name = nde::printable(use.id);
    link.hue = nde::Hue::Amber;
    link.brief = "↓ " + rate_text(use.received) + "  ↑ " + rate_text(use.sent);
    link.curves.resize(1);
    link.curves[0].title = _("Receiving, and sending as a thin line");
    link.curves[0].rate = true;
    push(link.curves[0].values, use.received);
    push(link.curves[0].others, use.sent);
    link.facts = {{_("Receiving"), rate_text(use.received)}, {_("Sending"), rate_text(use.sent)}};
  }
  number = 0;
  for (const Card &use : now.snapshot.cards) {
    Part &card = part("card " + use.id);
    card.title = nde::format(_("Graphics %d"), ++number);
    card.name = nde::printable(use.name);
    card.hue = nde::Hue::Rose;
    card.brief = percent_text(use.busy) + (use.degrees ? "  " + nde::format(_("%d °C"), static_cast<int>(std::lround(*use.degrees))) : "");
    card.curves.resize(use.all > 0 ? 2 : 1);
    card.curves[0].title = _("Use");
    push(card.curves[0].values, use.busy);
    card.facts = {{_("Use"), percent_text(use.busy)}};
    if (use.all > 0) {
      card.curves[1].title = _("Its memory in use");
      push(card.curves[1].values, static_cast<double>(use.used) / static_cast<double>(use.all));
      card.facts.emplace_back(_("Its memory"), gibibytes(use.used, use.all));
    }
    if (use.degrees) card.facts.emplace_back(_("Temperature"), nde::format(_("%d °C"), static_cast<int>(std::lround(*use.degrees))));
    if (use.watts) card.facts.emplace_back(_("Power"), nde::format(_("%d W"), static_cast<int>(std::lround(*use.watts))));
  }
  show_parts();
}

// Drives and networks come and go while we look.
void Performance::show_parts() {
  std::erase_if(parts_, [this](const Part &p) { return std::ranges::find(touched_, p.id) == touched_.end(); });
  std::ranges::sort(parts_, {}, [this](const Part &p) { return std::ranges::find(touched_, p.id) - touched_.begin(); });
  if (std::ranges::find(parts_, chosen_, &Part::id) == parts_.end()) chosen_ = parts_[0].id;
  if (cards_.size() != parts_.size()) {
    list_->clear();
    cards_.clear();
    list_->begin();
    for (std::size_t i = 0; i < parts_.size(); ++i)
      cards_.push_back(new PartCard(0, list_->y() + kGap, 10, *this, i));  // place() below knows where
    list_->end();
    place();
    list_->redraw();
  }
  if (has_each() != (each_key_->visible() != 0)) {  // the first figures don't have them yet
    place();
    redraw();
  }
  for (PartCard *card : cards_) card->redraw();
  detail_->redraw();
}

}  // namespace nexo
