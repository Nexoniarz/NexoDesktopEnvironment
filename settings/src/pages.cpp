// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pages of the settings.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Choice.H>
#include <NTK/N_Flex.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Slider.H>
#include <NTK/N_Switch.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <array>
#include <deque>
#include <set>
#include <utility>

#include "colours.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "look.hpp"
#include "senders.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "themes.hpp"
#include "window.hpp"

namespace nexo {

namespace {

constexpr int kKey = 36, kLine = 22, kGap = 12;

// The slider sends each step while it moves; these are few.
constexpr int kKelvinStep = 100, kWarmest = 2000, kDaylight = 6500;  // as nexo-settingsd has them

}  // namespace

void SettingsWindow::add_title(const std::string &text) {
  constexpr int kHeight = 40;
  auto *title = new N_Box(left(), y_, room(), kHeight);
  title->copy_label(text.c_str());
  title->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title->labelsize(N_Relief::type(RELIEF_TYPE_2XL).size);
  title->labelfont(NTK_HELVETICA_BOLD);
  y_ += kHeight + kGap;
}

void SettingsWindow::place(N_Widget *layout) {
  const int height = layout->height_for(room());
  layout->resize(left(), y_, room(), height);
  y_ += height + kGap;
}

void SettingsWindow::add_text(const std::string &text) {
  auto *box = new N_Text(text.c_str());
  box->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  place(box);
}

void SettingsWindow::add_switch(const std::string &text, bool on, std::function<void(bool)> changed) {
  auto *key = new N_Switch(left(), y_, room(), kKey);
  key->copy_label(text.c_str());
  key->value(on);
  key->on([key, changed = std::move(changed)] { changed(key->value() != 0); });
  y_ += kKey + kGap;
}

void SettingsWindow::add_setting_switch(const std::string &text, const char *setting) {
  add_switch(text, settings_.on(setting), [this, setting](bool on) { settings_.set(setting, on); });
}

void SettingsWindow::add_slider(const std::string &text, Range range, int value,
                                std::function<std::string(int)> shown,
                                std::function<void(int)> moved) {
  constexpr int kNumber = 72, kHeight = 28;
  auto *name = new N_Box(left(), y_, room(), kLine);
  name->copy_label(text.c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  y_ += kLine + 4;
  auto *number = new N_Box(left() + room() - kNumber, y_, kNumber, kHeight);
  number->align(NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE);
  number->copy_label(shown(value).c_str());
  auto *slider = new N_Slider(left(), y_, room() - kNumber - kGap, kHeight);
  slider->type(NTK_HOR_FILL_SLIDER);
  slider->bounds(range.from, range.to);
  slider->step(range.step);
  slider->value(std::clamp(value, std::min(range.from, range.to), std::max(range.from, range.to)));
  slider->copy_tooltip(text.c_str());
  slider->on([slider, number, shown = std::move(shown), moved = std::move(moved)] {
    const int now = static_cast<int>(slider->value());
    number->copy_label(shown(now).c_str());
    number->parent()->redraw();
    moved(now);
  });
  y_ += kHeight + kGap;
}

void SettingsWindow::add_setting_slider(const std::string &text, const char *setting, Range range,
                                        std::function<std::string(int)> shown) {
  add_slider(text, range, settings_.number(setting), std::move(shown),
             [this, setting](int value) { settings_.set(setting, std::int64_t{value}); });
}

namespace {

// A menu with a picture before each name. They are read when it opens for the first time, as there
// may be hundreds, and before that only the one that is chosen.
class PictureChoice : public N_Choice {
 public:
  PictureChoice(int x, int y, int w, int h, std::vector<std::string> icons)
      : N_Choice(x, y, w, h), icons_(std::move(icons)), labels_(icons_.size()), texts_(icons_.size()) {}
  ~PictureChoice() override {
    // The menu frees the texts that it has made, where the labels are now.
    for (std::size_t i = 0; i < texts_.size(); ++i)
      if (texts_[i]) own_item(i)->label(NTK_NORMAL_LABEL, texts_[i]);
  }
  PictureChoice(const PictureChoice &) = delete;
  PictureChoice &operator=(const PictureChoice &) = delete;

  void show_current() {
    if (value() >= 0) add_picture(static_cast<std::size_t>(value()));
  }
  int handle(int event) override {
    if (event == NTK_PUSH || event == NTK_KEYBOARD || event == NTK_SHORTCUT)
      for (std::size_t i = 0; i < icons_.size(); ++i) add_picture(i);
    return N_Choice::handle(event);
  }

 private:
  void add_picture(std::size_t i) {
    if (i >= icons_.size() || labels_[i].labelb) return;
    constexpr int kSide = 20;
    N_Image *icon = nde::find_icon(icons_[i], kSide);
    if (!icon) icon = nde::generic_icon(kSide);
    N_Menu_Item *item = own_item(i);
    if (!icon || !item->label()) return;
    names_.emplace_back("  " + std::string(item->label()));
    labels_[i].labela = reinterpret_cast<const char *>(icon);
    labels_[i].typea = NTK_IMAGE_LABEL;
    labels_[i].labelb = names_.back().c_str();
    labels_[i].typeb = NTK_NORMAL_LABEL;
    texts_[i] = item->label();
    item->multi_label(&labels_[i]);
  }
  N_Menu_Item *own_item(std::size_t i) { return const_cast<N_Menu_Item *>(menu()) + i; }  // NTK has no other way to its own copy

  const std::vector<std::string> icons_;
  std::vector<N_Multi_Label> labels_;
  std::vector<const char *> texts_;  // what the items had before their labels
  std::deque<std::string> names_;  // they stay where they are
};

}  // namespace

void SettingsWindow::add_menu(const std::string &text, const std::vector<std::string> &names, int current,
                              std::function<void(int)> chosen, std::vector<std::string> icons) {
  const int width = room() / 2;
  auto *name = new N_Box(left(), y_, room() - width - kGap, kKey);
  name->copy_label(text.c_str());
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  auto *menu = new PictureChoice(left() + room() - width, y_, width, kKey, std::move(icons));
  std::set<std::string> known;
  for (const std::string &original : names) {
    std::string unique = original;  // the menu puts lines with the same text into one
    for (int i = 2; !known.insert(unique).second; ++i) unique = original + " (" + std::to_string(i) + ")";
    std::string line;  // "/" would make a menu in the menu, "&" underline the next letter
    for (const char c : unique) {
      if (c == '/' || c == '\\' || c == '_') line += '\\';
      if (c == '&') line += '&';
      line += c;
    }
    menu->add(line.c_str(), 0, nullptr);
  }
  menu->value(current);
  menu->show_current();
  menu->copy_tooltip(text.c_str());
  menu->on([menu, chosen = std::move(chosen)] { chosen(menu->value()); });
  y_ += kKey + kGap;
}

N_Button *SettingsWindow::add_key(const std::string &text, int x) {
  constexpr int kWidth = 170;
  auto *key = new N_Button(x, y_, kWidth, kKey);
  key->copy_label(text.c_str());
  return key;
}

N_Input *SettingsWindow::add_field(Typing &typing, int width, std::function<void()> entered) {
  auto *field = new N_Input(left(), y_, width, kKey);
  field->value(typing.text.c_str());
  field->insert_position(std::min(typing.position, field->size()));
  field->when(NTK_WHEN_CHANGED | NTK_WHEN_ENTER_KEY_ALWAYS);
  field->on([field, &typing, entered = std::move(entered)] {
    typing = {field->value(), field->insert_position()};
    if (Ntk::callback_reason() == NTK_REASON_ENTER_KEY) entered();
  });
  return field;
}

void SettingsWindow::add_facts(const Facts &facts) {
  if (const int height = nde::add_facts(left(), y_, room(), facts)) y_ += height + kGap;
}

bool SettingsWindow::has_settings() {
  if (settings_.available()) return true;
  add_text(_("The settings service, nexo-settingsd, doesn't answer. Is it installed?"));
  return false;
}

void SettingsWindow::add_heading(const std::string &text) {
  auto *box = new N_Box(left(), y_, room(), kLine);
  box->copy_label(text.c_str());
  box->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  box->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  y_ += kLine + 4;
}

void SettingsWindow::fill_night_light() {
  add_title(_("Night light"));
  if (!has_settings()) return;
  add_text(_("Warmer colours in the evening are easier on the eyes."));
  add_setting_switch(_("Night light"), nde::kNightLight);
  // To the right is warmer, which are fewer kelvins.
  add_slider(_("Warmth"), {0, kDaylight - kWarmest, kKelvinStep},
             kDaylight - settings_.number(nde::kNightLightTemperature),
             // TRANSLATORS: the temperature of light, in kelvins
             [](int warmth) { return nde::format(_("%d K"), kDaylight - warmth); },
             [this](int warmth) {
               settings_.set(nde::kNightLightTemperature, std::int64_t{kDaylight - warmth});
             });
}

void SettingsWindow::fill_notifications() {
  add_title(_("Notifications"));
  if (!has_settings()) return;
  add_setting_switch(_("Do not disturb"), nde::kDoNotDisturb);
  add_text(_("Only critical notifications are shown then, such as an empty battery."));
  add_senders();
}

// Those that have sent some, and those that are off, by name.
void SettingsWindow::add_senders() {
  add_heading(_("Programs"));
  const std::set<std::string> muted = nde::read_muted(settings_.text(nde::kMutedPrograms));
  std::vector<nde::Sender> all = nde::read_senders();
  for (const std::string &key : muted)
    if (std::ranges::find(all, key, &nde::Sender::key) == all.end()) all.push_back({key, key});
  for (nde::Sender &sender : all) {
    if (const nde::App *app = apps_.get(sender.key + ".desktop")) sender.name = app->name;
    sender.name = nde::printable(sender.name.empty() ? sender.key : sender.name);
  }
  std::ranges::sort(all, [](const nde::Sender &a, const nde::Sender &b) {
    return std::pair(nde::plain(a.name), a.key) < std::pair(nde::plain(b.name), b.key);
  });
  for (const nde::Sender &sender : all)
    add_switch(sender.name, !muted.contains(sender.key), [this, key = sender.key](bool on) {
      std::set<std::string> keys = nde::read_muted(settings_.text(nde::kMutedPrograms));
      if (on) keys.erase(key);
      else keys.insert(key);
      settings_.set(nde::kMutedPrograms, nde::muted_text(keys));
    });
  add_text(all.empty() ? _("Programs will be here when they have sent a notification.")
                       : _("Nothing at all is shown or kept from a program that is switched off, not even what is critical."));
}

void SettingsWindow::add_minutes(const std::string &text, const char *setting) {
  static constexpr std::array<int, 9> kMinutes{0, 1, 2, 5, 10, 15, 30, 60, 120};
  std::vector<std::string> names{_("Never")};
  for (std::size_t i = 1; i < kMinutes.size(); ++i)
    names.push_back(nde::format(ngettext("After %d minute", "After %d minutes", static_cast<unsigned long>(kMinutes[i])), kMinutes[i]));
  const auto at = std::ranges::find(kMinutes, settings_.number(setting));
  add_menu(text, names, at == kMinutes.end() ? -1 : static_cast<int>(at - kMinutes.begin()), [this, setting](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < kMinutes.size())
      settings_.set(setting, std::int64_t{kMinutes[static_cast<std::size_t>(i)]});
  });
}

void SettingsWindow::fill_clipboard() {
  add_title(_("Clipboard"));
  if (!has_settings()) return;
  add_text(_("Super+V shows what you have copied before, to use it again."));
  add_setting_switch(_("Remember what was copied"), nde::kClipboardHistory);
  if (settings_.on(nde::kClipboardHistory)) add_minutes(_("Forget it"), nde::kClipboardForget);
  add_text(_("It is only in the memory: at the latest it is gone when you log out, and at once when you switch this off. "
             "What password managers copy is never remembered."));
}

void SettingsWindow::fill_lock() {
  constexpr const char *kLock = "nexo-lock";
  add_title(_("Lock screen"));
  if (!has_settings()) return;
  if (!nde::has_program(kLock)) return add_text(_("The program nexo-lock, which is part of NexoLogin, isn't installed."));
  add_text(_("Nobody gets at your programs then without your password."));
  add_minutes(_("Lock when nobody does anything"), nde::kLockAfter);
  add_setting_switch(_("Lock before the computer sleeps"), nde::kLockOnSleep);
  add_key(_("Lock now"), left())->on([this] {
    if (nde::launch({kLock}, "") != 0) n_alert("%s", _("The screen can't be locked."));
    else redraw();
  });
  y_ += kKey + kGap;
  add_heading(_("Look of the lock screen and the login screen"));
  static constexpr std::array<const char *, 3> kBackgrounds{"desktop", "picture", "colour"};
  auto *background = new N_Segmented(left(), y_, room(), kKey);
  for (const char *name : {_("Like the desktop"), _("Another picture"), _("Only a colour")}) background->add(name);
  const std::string now = settings_.text(nde::kLockBackground);
  background->value(static_cast<int>(std::ranges::find(kBackgrounds, now) - kBackgrounds.begin()));
  const auto choose = [this] {
    ask_for_file(nde::background_question(settings_.text(nde::kLockPicture)), [this](const std::string &file) {
      settings_.set(nde::kLockPicture, file);
      settings_.set(nde::kLockBackground, std::string("picture"));
      refresh();
    });
    refresh();  // nothing chosen: what was there before
  };
  background->on([this, background, choose] {
    const auto chosen = static_cast<std::size_t>(background->value());
    if (chosen >= kBackgrounds.size()) return;
    if (chosen == 1 && settings_.text(nde::kLockPicture).empty()) return choose();
    settings_.set(nde::kLockBackground, std::string(kBackgrounds[chosen]));
    refresh();
  });
  y_ += kKey + kGap;
  if (now == "picture") {
    const std::string file = settings_.text(nde::kLockPicture);
    N_Button *key = add_key(_("Choose a picture…"), left());
    key->copy_tooltip(nde::printable(file).c_str());
    key->on(choose);
    y_ += kKey + kGap;
  }
  if (now != "colour") add_setting_switch(_("Blur it behind the password"), nde::kLockBlur);
  add_setting_switch(_("The login screen shows it too, where everybody can see it"), nde::kLockAtLogin);
}

}  // namespace nexo
