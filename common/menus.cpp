// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "menus.hpp"

#include <NTK/N_Image.H>
#include <NTK/N_Multi_Label.H>
#include <NTK/N_Window.H>

#include <algorithm>
#include <array>
#include <cstring>

#include "apps.hpp"
#include "i18n.hpp"
#include "icons.hpp"

namespace nde {

namespace {

// "&" and "@" mean something in NTK's labels.
std::string label_text(const std::string &text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '&' || ch == '@') out += ch;
    out += ch;
  }
  return out;
}

}  // namespace

N_Menu_Item &Menu::item(const std::string &text, N_Image *icon) {
  N_Menu_Item &it = items_.emplace_back();
  std::memset(static_cast<void *>(&it), 0, sizeof(it));  // plain data, as NTK's own menus
  runs_.emplace_back();
  const std::string &kept = texts_.emplace_back((icon ? "  " : "") + label_text(text));
  it.label(kept.c_str());
  it.labelfont(NTK_HELVETICA);
  it.labelsize(NTK_NORMAL_SIZE);
  if (icon) {
    N_Multi_Label &label = labels_.emplace_back();
    label.typea = NTK_IMAGE_LABEL;
    label.labela = reinterpret_cast<const char *>(icon);  // how NTK takes pictures here
    label.typeb = NTK_NORMAL_LABEL;
    label.labelb = kept.c_str();
    it.multi_label(&label);
  }
  return it;
}

void Menu::add(const std::string &text, Run run, N_Image *icon) {
  item(text, icon);
  runs_.back() = std::move(run);
}

void Menu::add(const std::string &text, const char *symbol, Run run) { add(text, std::move(run), first_icon({symbol}, kMenuIcon)); }

void Menu::divider() {
  if (!items_.empty()) items_.back().flags |= NTK_MENU_DIVIDER;
}

void Menu::begin(const std::string &text, N_Image *icon) {
  item(text, icon).flags |= NTK_SUBMENU;
}

void Menu::end() {
  std::memset(static_cast<void *>(&items_.emplace_back()), 0, sizeof(N_Menu_Item));
  runs_.emplace_back();
}

void Menu::add_check(const std::string &text, bool on, Run run) {
  add(text, std::move(run));
  check_last(on);
}

void Menu::check_last(bool on) { items_.back().flags |= NTK_MENU_TOGGLE | (on ? NTK_MENU_VALUE : 0); }

void Menu::show_key(int shortcut) {
  items_.back().shortcut_ = shortcut;
  texts_.back() += "    ";  // NTK leaves hardly any room before the key
  // With a picture the label is a pair, and its text is in there.
  if (items_.back().labeltype() == NTK_MULTI_LABEL) labels_.back().labelb = texts_.back().c_str();
  else items_.back().label(texts_.back().c_str());
}

void Menu::disable_last() { items_.back().flags |= NTK_MENU_INACTIVE; }

void Menu::show(int x, int bar_height) { show_at(x, 0, 1, bar_height); }

void Menu::show_at(const N_Widget &at) { show_at(at.x(), at.y(), at.w(), at.h()); }

void Menu::show_at(int x, int y, int w, int h) {
  if (items_.empty()) return;
  end();
  run(items_.data()->pulldown(x, y, w, h));
}

const N_Menu_Item *Menu::items() {
  end();
  return items_.data();
}

void Menu::run(const N_Menu_Item *chosen) const {
  if (!chosen) return;
  const auto index = static_cast<std::size_t>(chosen - items_.data());
  if (index >= runs_.size() || !runs_[index]) return;
  const Run run = runs_[index];  // it may make this menu anew
  run();
}

std::vector<std::pair<std::string, std::vector<const App *>>> programs_by_category(
    const Apps &apps) {
  // The main categories of the Desktop Menu Specification. A program that
  // has several is under the first of them here.
  const std::array<std::pair<const char *, const char *>, 11> categories{{
      {"Settings", _("Settings")},
      {"Game", _("Games")},
      {"Development", _("Development")},
      {"Education", _("Education")},
      {"Science", _("Science")},
      {"Office", _("Office")},
      {"Graphics", _("Graphics")},
      {"AudioVideo", _("Sound and Video")},
      {"Network", _("Internet")},
      {"System", _("System")},
      {"Utility", _("Accessories")},
  }};
  std::vector<std::pair<std::string, std::vector<const App *>>> out;
  for (const auto &[key, name] : categories) out.emplace_back(name, std::vector<const App *>{});
  out.emplace_back(_("Other"), std::vector<const App *>{});
  for (const auto &[id, app] : apps.all()) {
    if (!app.listed) continue;
    const auto it = std::ranges::find_if(categories, [&](const auto &c) {
      return std::ranges::find(app.categories, c.first) != app.categories.end();
    });
    out[static_cast<std::size_t>(it - categories.begin())].second.push_back(&app);
  }
  std::erase_if(out, [](const auto &group) { return group.second.empty(); });
  for (auto &[name, list] : out)
    std::ranges::sort(list, [](const App *a, const App *b) {
      return std::strcoll(a->name.c_str(), b->name.c_str()) < 0;
    });
  return out;
}

}  // namespace nde
