// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "path_bar.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

#include "i18n.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

PathBar::PathBar(int x, int y, int w, int h, std::function<void(const fs::path &)> chosen)
    : N_Group(x, y, w, h), chosen_(std::move(chosen)) {
  end();
  resizable(nullptr);
}

void PathBar::on_drop(std::function<void(const fs::path &, const std::vector<fs::path> &)> drop) {
  drops_.host({.takes = [this](int step) { return !steps_.at(static_cast<std::size_t>(step)).empty(); },
               .drop = [this, drop = std::move(drop)](int step, const std::vector<fs::path> &files) {
                 drop(steps_.at(static_cast<std::size_t>(step)), files);
               }});
}

int PathBar::step_under_mouse() const {
  for (int i = 0; i < children() && static_cast<std::size_t>(i) < steps_.size(); ++i)
    if (Ntk::event_inside(child(i))) return i;
  return -1;
}

void PathBar::show_folder(const fs::path &folder) {
  folder_ = folder;
  name_.clear();
  field_ = nullptr;
  fill();
}

void PathBar::show_name(const std::string &name) {
  folder_.clear();
  name_ = name;
  field_ = nullptr;
  fill();
}

void PathBar::resize(int px, int py, int pw, int ph) {
  N_Widget::resize(px, py, pw, ph);
  if (field_) field_->resize(px, py, pw, ph);
  else fill();
}

void PathBar::fill() {
  for (int i = children() - 1; i >= 0; --i) {  // later: one of them may have called us
    N_Widget *old = child(i);
    remove(old);
    Ntk::delete_widget(old);
  }
  struct Step {
    std::string text;
    fs::path folder;
    int width;
  };
  constexpr int kPad = 12, kEdge = 4;
  n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
  const auto step = [](const std::string &name, const fs::path &folder) {
    constexpr int kWidest = 180;
    const std::string text = nde::shortened(nde::printable(name), kWidest);
    return Step{text, folder, static_cast<int>(std::ceil(n_width(text.c_str()))) + 2 * kPad};
  };
  std::vector<Step> steps;  // from here up
  const char *home = std::getenv("HOME");
  for (fs::path at = folder_; !at.empty(); at = at.parent_path()) {
    if (home && at == fs::path(home)) {
      steps.push_back(step(_("Home"), at));
      break;
    }
    if (at == at.root_path()) {
      steps.push_back(step("/", at));
      break;
    }
    steps.push_back(step(at.filename().string(), at));
  }
  if (!name_.empty()) steps.push_back(step(name_, {}));
  // As many as fit, the nearest ones.
  int width = 2 * kEdge;
  std::size_t fit = 0;
  while (fit < steps.size() && (fit == 0 || width + steps[fit].width <= w())) width += steps[fit++].width;
  steps.resize(fit);
  std::ranges::reverse(steps);
  begin();
  steps_.clear();
  int left = x() + kEdge;
  for (std::size_t i = 0; i < steps.size(); ++i) {
    auto *key = new N_Button(left, y() + 3, std::min(steps[i].width, x() + w() - left), h() - 6);
    N_Relief::style(key, RELIEF_STYLE_QUIET);
    key->copy_label(steps[i].text.c_str());
    if (i + 1 == steps.size()) key->labelfont(NTK_HELVETICA_BOLD);
    if (!steps[i].folder.empty()) key->on([this, folder = steps[i].folder] { chosen_(folder); });
    steps_.push_back(steps[i].folder);
    left += steps[i].width;
  }
  end();
  redraw();
}

void PathBar::edit(const std::string &typed) {
  if (field_) return static_cast<void>(field_->take_focus());
  for (int i = 0; i < children(); ++i) child(i)->hide();
  begin();
  field_ = new N_Input(x(), y(), w(), h());
  end();
  field_->value(!typed.empty() ? typed.c_str() : folder_.c_str());
  field_->insert_position(typed.empty() ? 0 : field_->size(), field_->size());
  field_->when(NTK_WHEN_ENTER_KEY_ALWAYS);
  field_->on([this] {
    std::string text = field_->value();
    const char *home = std::getenv("HOME");
    if (home && (text == "~" || text.starts_with("~/"))) text.replace(0, 1, home);
    stop_editing();
    if (!text.empty()) chosen_(text);
  });
  field_->take_focus();
  redraw();
}

void PathBar::stop_editing() {
  if (!std::exchange(field_, nullptr)) return;
  fill();
}

int PathBar::handle(int event) {
  if (field_ && event == NTK_KEYBOARD && Ntk::event_key() == NTK_Escape) {
    stop_editing();
    return 1;
  }
  if (!field_)
    if (const auto used = drops_.handle(event, step_under_mouse(), *this)) return *used;
  if (N_Group::handle(event)) return 1;
  if (event == NTK_PUSH && !field_ && !folder_.empty()) {  // beside the keys
    edit();
    return 1;
  }
  return 0;
}

void PathBar::draw() {
  if (damage() & ~NTK_DAMAGE_CHILD) {
    n_rectf(x(), y(), w(), h(), parent()->color());
    N_Theme::fill_rounded(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::color(RELIEF_PLANE));
  }
  N_Group::draw();
  if (const int on = drops_.over(); on >= 0 && on < children()) {
    const N_Widget &key = *child(on);
    N_Theme::line_rounded(key.x(), key.y(), key.w(), key.h(), N_Relief::radius(RELIEF_RADIUS_KEY), N_Relief::rgb(RELIEF_ACCENT), 2);
  }
}

}  // namespace nexo
