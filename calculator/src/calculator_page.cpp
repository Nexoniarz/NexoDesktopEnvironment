// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Button.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>

#include "i18n.hpp"
#include "menus.hpp"
#include "pages.hpp"

namespace nexo {

namespace {

constexpr int kPastWidth = 250, kPastLine = 52, kBar = 16;
constexpr std::size_t kMostPast = 200;
constexpr int kBrief = 14, kBriefWhole = 20;  // digits, where there isn't room for all

struct Offered {
  const char *shown, *text;
};
// What has no key of its own.
constexpr Offered kPowers[] = {{"cbrt(x)", "cbrt("}, {"log(x; b)", "log("}, {"log2(x)", "log2("}, {"exp(x)", "exp("}, {"root(x; n)", "root("}};
constexpr Offered kAngles[] = {{"cot(x)", "cot("}, {"sec(x)", "sec("}, {"csc(x)", "csc("}, {"acot(x)", "acot("}};
constexpr Offered kHyperbolic[] = {{"sinh(x)", "sinh("},   {"cosh(x)", "cosh("},   {"tanh(x)", "tanh("},
                                   {"asinh(x)", "asinh("}, {"acosh(x)", "acosh("}, {"atanh(x)", "atanh("}};
constexpr Offered kRounding[] = {{"round(x)", "round("}, {"round(x; n)", "round("}, {"floor(x)", "floor("}, {"ceil(x)", "ceil("},
                                 {"trunc(x)", "trunc("}, {"frac(x)", "frac("},      {"sign(x)", "sign("}};
constexpr Offered kWhole[] = {{"ncr(n; k)", "ncr("}, {"npr(n; k)", "npr("}, {"gcd(a; b)", "gcd("}, {"lcm(a; b)", "lcm("}, {"mod(a; b)", "mod("}};
constexpr Offered kMany[] = {{"min(a; b; …)", "min("}, {"max(a; b; …)", "max("}, {"sum(a; b; …)", "sum("}, {"avg(a; b; …)", "avg("}, {"rand()", "rand()"}};
constexpr Offered kConstants[] = {{"pi", "π"}, {"e", "e"}, {"phi", "phi"}, {"tau", "tau"}};

}  // namespace

class CalculatorPage::PastList : public N_Widget {
 public:
  explicit PastList(CalculatorPage &page) : N_Widget(0, 0, 10, 10), page_(page) {}

  int handle(int event) override {
    if (event == NTK_ENTER || event == NTK_LEAVE || event == NTK_MOVE) {
      redraw();
      return 1;
    }
    if (event == NTK_PUSH) return 1;
    if (event == NTK_RELEASE && Ntk::event_inside(this)) {
      const auto index = static_cast<std::size_t>((Ntk::event_y() - y()) / kPastLine);
      if (index >= page_.session_.past.size()) return 1;
      const Session::Past past = page_.session_.past[index];
      if ((Ntk::event_y() - y()) % kPastLine < kPastLine / 2) page_.entry_->set(past.text);
      else page_.entry_->put(past.result.starts_with('-') ? '(' + past.result + ')' : past.result);
      if (page_.past_over_) page_.toggle_past();  // the keys are wanted again
      page_.entry_->take_focus();
      return 1;
    }
    return N_Widget::handle(event);
  }

 protected:
  void draw() override {
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const auto &all = page_.session_.past;
    constexpr int kInset = 8, kTop = 4, kHalf = kPastLine / 2 - kTop;
    if (all.empty()) {
      draw_words(_("What you calculate will be here"), x() + kInset, y(), w() - 2 * kInset, kPastLine, RELIEF_TYPE_LABEL, RELIEF_TEXT_MUTED);
      return;
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
      const int top = y() + static_cast<int>(i) * kPastLine;
      if (!n_not_clipped(x(), top, w(), kPastLine)) continue;
      const bool over = Ntk::belowmouse() == this && Ntk::event_y() >= top && Ntk::event_y() < top + kPastLine;
      if (over) {  // the half that a click takes
        const int half = Ntk::event_y() < top + kPastLine / 2 ? 0 : kPastLine / 2;
        N_Theme::fill_rounded(x(), top + half, w(), kPastLine / 2, N_Relief::radius(RELIEF_RADIUS_SMALL), N_Relief::color(RELIEF_HOVER));
      }
      draw_words(all[i].text, x() + kInset, top + kTop, w() - 2 * kInset, kHalf, RELIEF_TYPE_LABEL, RELIEF_TEXT_SECONDARY, NTK_ALIGN_RIGHT);
      draw_words(with_groups(all[i].brief), x() + kInset, top + kPastLine / 2, w() - 2 * kInset, kHalf, RELIEF_TYPE_LG, RELIEF_TEXT, NTK_ALIGN_RIGHT);
    }
  }

 private:
  CalculatorPage &page_;
};

CalculatorPage::CalculatorPage(Session &session) : session_(session) {
  angle_ = new N_Segmented(0, 0, 10, 10);
  angle_->add(_("Degrees"));
  angle_->add(_("Radians"));
  angle_->add(_("Gradians"));
  angle_->visible_focus(0);
  angle_->value(static_cast<int>(session_.angle));
  angle_->on([this] {
    session_.angle = static_cast<Angle>(angle_->value());
    look();
  });
  entry_ = new Entry([this] { look(); }, [this] { enter(); });
  entry_->copy_tooltip(_("Write a calculation, such as 2sin(30) + √2, or a = 5 to keep a value"));
  result_ = new Result;
  entry_->on_copy([this] { return result_->copied(); });
  const std::string point(1, session_.point());
  const auto digit = [](const char *label) { return Key{label, label, {}, RELIEF_STYLE_KEY}; };
  const std::vector<Key> keys{
      {"sin", "sin("}, {"cos", "cos("}, {"tan", "tan("}, {"π", "π"}, {"ans", "ans", {}, RELIEF_STYLE_QUIET, 1, _("The last result")},
      {"(", "("}, {")", ")"}, {"AC", "", [this] { entry_->set(""); }, RELIEF_STYLE_QUIET, 1, _("Clear")}, {"⌫", "", [this] { entry_->back(); }},

      {"asin", "asin("}, {"acos", "acos("}, {"atan", "atan("}, {"e", "e"}, {"ƒ…", "", [this] { more_functions(); }, RELIEF_STYLE_QUIET, 1, _("More functions")},
      digit("7"), digit("8"), digit("9"), {"÷", "÷"},

      {"ln", "ln("}, {"log", "log("}, {"√", "√("}, {"xʸ", "^"}, {"x²", "²"}, digit("4"), digit("5"), digit("6"), {"×", "×"},

      {"eˣ", "e^("}, {"10ˣ", "10^("}, {"ⁿ√", "root(", {}, RELIEF_STYLE_QUIET, 1, "root(x; n)"}, {"x!", "!"}, {"|x|", "abs("},
      digit("1"), digit("2"), digit("3"), {"−", "−"},

      {"mod", " mod "}, {"%", "%"}, {"°", "°"}, {"x⁻¹", "^(−1)"}, {";", "; "}, digit("0"), {point, point, {}, RELIEF_STYLE_KEY},
      {"=", "", [this] { enter(); entry_->take_focus(); }, RELIEF_STYLE_PRIMARY}, {"+", "+"}};
  constexpr int kColumns = 9;
  keys_ = new Keypad(*entry_, kColumns, keys);
  past_ = new N_Scroll(0, 0, 10, 10);
  past_->type(N_Scroll::VERTICAL);
  past_->box(NTK_FLAT_BOX);
  past_->color(N_Relief::color(RELIEF_PLANE));
  list_ = new PastList(*this);
  past_->end();
  clear_ = new N_Button(0, 0, 10, 10);
  clear_->copy_label(_("Forget all"));
  clear_->visible_focus(0);
  clear_->on([this] {
    session_.past.clear();
    session_.variables.clear();
    fill_past();
    look();
  });
  made();
}

void CalculatorPage::place() {
  constexpr int kEntry = 46, kResult = 74;
  const bool past = past_on_ && has_room(), over = past_over_ && !has_room();
  const int width = w() - 2 * kPad - (past ? kPastWidth + kPad : 0), left = x() + kPad;
  int at = y() + kGap;
  angle_->resize(left, at, std::min(width, 330), kLine);
  at += kLine + kGap;
  entry_->resize(left, at, width, kEntry);
  at += kEntry;
  result_->resize(left, at, width, kResult);
  at += kResult + kGap;
  keys_->resize(left, at, width, std::max(y() + h() - kPad - at, 1));
  for (N_Widget *part : {static_cast<N_Widget *>(past_), static_cast<N_Widget *>(clear_)}) {
    if (past || over) part->show();
    else part->hide();
  }
  if (over) {
    keys_->hide();
    past_->resize(left, at, width, std::max(y() + h() - kPad - kLine - kGap - at, 1));
    clear_->resize(left, y() + h() - kPad - kLine, width, kLine);
    return fill_past();
  }
  keys_->show();
  if (!past) return;
  const int column = left + width + kPad;
  past_->resize(column, y() + kGap, kPastWidth, h() - kGap - kPad - kLine - kGap);
  clear_->resize(column, y() + h() - kPad - kLine, kPastWidth, kLine);
  fill_past();
}

bool CalculatorPage::has_room() const {
  constexpr int kLeastKeys = 420;
  return w() >= kPastWidth + kLeastKeys;
}

void CalculatorPage::toggle_past() {
  if (has_room()) return show_past(!past_on_);
  past_over_ = !past_over_;
  place();
  entry_->take_focus();
  redraw();
}

void CalculatorPage::show_past(bool on) {
  past_on_ = on;
  place();
  redraw();
}

void CalculatorPage::set_angle(Angle angle) {
  session_.angle = angle;
  angle_->value(static_cast<int>(angle));
}

void CalculatorPage::fill_past() {
  past_->scroll_to(0, 0);
  const int lines = std::max(static_cast<int>(session_.past.size()), 1);
  list_->resize(past_->x(), past_->y(), past_->w() - kBar, lines * kPastLine);
  if (session_.past.empty() && session_.variables.empty()) clear_->deactivate();
  else clear_->activate();
  past_->redraw();
}

void CalculatorPage::look() {
  if (entry_->size() == 0) return result_->show_value({}, {}, {}, false);
  try {
    const Real value = Expression(entry_->value(), session_.comma).value(session_.variables, session_.angle);
    const std::string text = value.text(session_.point());
    result_->show_value(with_groups(text), text, {}, false);
  } catch (const CalcError &) {
    result_->show_value({}, {}, {}, false);  // it isn't finished; Enter says what is wrong
  }
}

void CalculatorPage::enter() {
  if (entry_->size() == 0) return;
  const std::string written = entry_->value();
  try {
    const Expression expression(written, session_.comma);
    const Real value = expression.value(session_.variables, session_.angle);
    const std::string text = value.text(session_.point());
    if (!expression.assigns().empty()) session_.variables[expression.assigns()] = value;
    session_.variables["ans"] = value;
    std::string note;
    if (const std::optional<Fraction> f = as_fraction(value)) note = "= " + std::to_string(f->above) + '/' + std::to_string(f->below);
    else if (!value.exact()) note = _("Rounded");
    result_->show_value(with_groups(text), text, note, true);
    if (session_.past.empty() || session_.past[0].text != written || session_.past[0].result != text) {
      session_.past.insert(session_.past.begin(), {written, text, value.text(session_.point(), value.whole() ? kBriefWhole : kBrief)});
      if (session_.past.size() > kMostPast) session_.past.pop_back();
    }
    entry_->insert_position(entry_->size());
    entry_->done();
    fill_past();
  } catch (const CalcError &error) {
    result_->show_problem(error_text(error));
    if (error.problem == Problem::Syntax) entry_->insert_position(static_cast<int>(error.at));
  }
}

void CalculatorPage::more_functions() {
  nde::Menu menu;
  const auto group = [&](const char *title, std::span<const Offered> all) {
    menu.begin(title, nullptr);
    for (const Offered &one : all) menu.add(one.shown, [this, &one] { entry_->put(one.text); });
    menu.end();
  };
  group(_("Powers and logarithms"), kPowers);
  group(_("Angles"), kAngles);
  group(_("Hyperbolic"), kHyperbolic);
  group(_("Rounding"), kRounding);
  group(_("Whole numbers"), kWhole);
  group(_("Many numbers"), kMany);
  group(_("Constants"), kConstants);
  if (!session_.variables.empty()) {
    menu.begin(_("Your values"), nullptr);
    for (const auto &[name, value] : session_.variables)
      menu.add(name + " = " + value.text(session_.point(), kBrief), [this, name] { entry_->put(name); });
    menu.end();
  }
  constexpr std::size_t kMore = 13;
  menu.show_at(keys_->key(kMore));
}

}  // namespace nexo
