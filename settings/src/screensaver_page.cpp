// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The screensaver: our scenes, those of XScreenSaver, and programs that the user adds.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Segmented.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

#include "i18n.hpp"
#include "launch.hpp"
#include "look.hpp"
#include "saver_list.hpp"
#include "scenes.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr int kSceneWidth = 160, kSceneHeight = 90;
constexpr double kMoment = 26;  // of each scene, for its small picture: there is enough to see

// The chosen one, moving.
class MovingPreview : public N_Box {
 public:
  MovingPreview(int x, int y, int w, int h, std::unique_ptr<nde::Scene> scene) : N_Box(x, y, w, h), scene_(std::move(scene)) {
    scene_->prepare(seconds(), w, h);
    Ntk::add_timeout(scene_->pause(), on_time, this);
  }
  ~MovingPreview() override { Ntk::remove_timeout(on_time, this); }

 protected:
  void draw() override {
    n_push_clip(x(), y(), w(), h());
    scene_->draw(seconds(), x(), y(), w(), h());
    n_pop_clip();
    nde::round_off(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), parent()->color());
  }

 private:
  double seconds() const { return kMoment + std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count(); }
  static void on_time(void *self) {
    auto *preview = static_cast<MovingPreview *>(self);
    if (preview->visible_r()) {
      preview->scene_->prepare(preview->seconds(), preview->w(), preview->h());
      preview->redraw();
    }
    Ntk::repeat_timeout(preview->scene_->pause(), on_time, self);
  }

  const std::unique_ptr<nde::Scene> scene_;
  const std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
};

}  // namespace

void SettingsWindow::fill_screensaver() {
  constexpr const char *kProgram = "nexo-screensaver";
  add_title(_("Screensaver"));
  if (!has_settings()) return;
  const std::string chosen = settings_.text(nde::kScreensaver);
  const nde::Saver saver = nde::saver_by_id(chosen);
  if (!nde::has_program("nexo-lock-watch")) add_text(_("It can only come by itself when NexoLogin is installed."));
  if (saver.program.empty() && !saver.id.empty()) {
    constexpr int kPreviewWidth = 360, kPreviewHeight = 202;
    new MovingPreview(left(), y_, kPreviewWidth, kPreviewHeight, nde::make_scene(saver.id, settings_.text(nde::kScreensaverPictures)));
    y_ += kPreviewHeight + kGap;
  }
  add_minutes(_("When nobody does anything"), nde::kScreensaverAfter);
  N_Button *attempt = add_key(_("Try it"), left());
  if (chosen.empty()) attempt->deactivate();
  attempt->on([this] {
    if (nde::launch({kProgram}, "") != 0) n_alert("%s", _("The screensaver can't be started."));
    else redraw();
  });
  y_ += kKey + 2 * kGap;
  const std::vector<nde::Saver> theirs = nde::xscreensavers(nde::data_folders());
  // First those that the chosen one belongs to.
  if (!savers_part_) savers_part_ = std::ranges::find(theirs, chosen, &nde::Saver::id) != theirs.end() ? 1 : 0;
  auto *parts = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: whose screensavers: those of this desktop, or of the program XScreenSaver
  for (const char *name : {_("From NDE"), _("From XScreenSaver")}) parts->add(name);
  parts->value(*savers_part_);
  parts->on([this, parts] {
    savers_part_ = parts->value();
    refresh();
  });
  y_ += kKey + 2 * kGap;
  if (*savers_part_ == 1) return add_xscreensavers(theirs, chosen);
  add_scenes(chosen);
  if (saver.id == "pictures") add_saver_pictures();
  add_saver_programs(chosen);
}

// Two columns of names: one picture of each would mean to run them all.
void SettingsWindow::add_xscreensavers(const std::vector<nde::Saver> &all, const std::string &chosen) {
  if (all.empty()) return add_text(_("When XScreenSaver is installed, its screensavers are here. Its own service isn't needed."));
  constexpr int kColumns = 2;
  const int width = (room() - kGap) / kColumns;
  int column = 0;
  for (const nde::Saver &one : all) {
    auto *key = new N_Button(left() + column * (width + kGap), y_, width, kKey);
    key->copy_label(nde::shortened(nde::printable(one.name), width - 2 * kGap).c_str());
    N_Relief::style(key, one.id == chosen ? RELIEF_STYLE_PRIMARY : RELIEF_STYLE_KEY);
    key->on([this, id = one.id] {
      settings_.set(nde::kScreensaver, id);
      refresh();
    });
    if (++column < kColumns) continue;
    column = 0;
    y_ += kKey + kGap;
  }
  if (column > 0) y_ += kKey + kGap;
}

void SettingsWindow::add_scenes(const std::string &chosen) {
  const int columns = std::max((room() + kGap) / (kSceneWidth + kGap), 1), width = (room() + kGap) / columns - kGap;
  int column = 0;
  const auto add = [&](const std::string &id, const std::string &name, std::function<void(int, int, int, int)> paint) {
    nde::add_choice(left() + column * (width + kGap), y_, width, kSceneHeight, name, [id, chosen] { return id == chosen; }, std::move(paint))
        ->on([this, id] { settings_.set(nde::kScreensaver, id); });
    if (++column < columns) return;
    column = 0;
    y_ += kSceneHeight + kGap;
  };
  for (const std::string_view scene : nde::kScenes) {
    const std::string id(scene);
    std::shared_ptr<nde::Scene> picture = nde::make_scene(id, settings_.text(nde::kScreensaverPictures));
    picture->prepare(kMoment, width, kSceneHeight);
    add(id, nde::scene_label(id), [picture](int x, int y, int w, int h) { picture->draw(kMoment, x, y, w, h); });
  }
  add("", _("None"), [](int x, int y, int w, int h) { n_rectf(x, y, w, h, N_Relief::color(RELIEF_WELL)); });
  if (column > 0) y_ += kSceneHeight + kGap;
}

void SettingsWindow::add_saver_pictures() {
  const std::string folder = settings_.text(nde::kScreensaverPictures);
  N_Button *key = add_key(_("Folder with pictures…"), left());
  if (!folder.empty()) key->copy_tooltip(nde::printable(folder).c_str());
  key->on([this, folder] {
    nde::FileQuestion question;
    question.kind = nde::FileQuestion::Kind::Folder;
    question.title = _("Folder with pictures");
    question.where = folder;
    ask_for_file(std::move(question), [this](const std::string &file) { settings_.set(nde::kScreensaverPictures, file); });
  });
  y_ += kKey + kGap;
}

void SettingsWindow::add_saver_programs(const std::string &chosen) {
  add_heading(_("Others"));
  const std::vector<nde::Saver> all = nde::savers_in(nde::own_savers());
  if (!all.empty()) {
    std::vector<std::string> names;
    for (const nde::Saver &one : all) names.push_back(nde::printable(one.name));
    const auto at = std::ranges::find(all, chosen, &nde::Saver::id);
    add_menu(_("Programs"), names, at == all.end() ? -1 : static_cast<int>(at - all.begin()), [this, all](int i) {
      if (i >= 0 && static_cast<std::size_t>(i) < all.size()) settings_.set(nde::kScreensaver, all[static_cast<std::size_t>(i)].id);
    });
  }
  add_text(_("A program of your own has to draw into the window whose number it gets, as those of XScreenSaver do."));
  add_key(_("Add a program…"), left())->on([this] {
    nde::FileQuestion question;
    question.title = _("Program for the screensaver");
    ask_for_file(std::move(question), [this](const std::string &file) {
      const std::string id = nde::add_saver(nde::own_savers(), file);
      if (id.empty()) return n_alert("%s", _("This file isn't a program that can be started."));
      settings_.set(nde::kScreensaver, id);
      refresh();
    });
  });
  y_ += kKey + kGap;
}

}  // namespace nexo
