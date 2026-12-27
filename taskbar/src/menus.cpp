// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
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

struct Category {
  const char *key, *icon, *name;
};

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

void Menu::show(const N_Widget &at) {
  end();
  const N_Menu_Item *chosen = items_.data()->pulldown(at.x(), 0, at.w(), at.window()->h());
  if (!chosen) return;
  const auto index = static_cast<std::size_t>(chosen - items_.data());
  if (index < runs_.size() && runs_[index]) runs_[index]();
}

void add_programs(Menu &menu, const Apps &apps, const std::function<void(const App &)> &run) {
  // The main categories of the Desktop Menu Specification. A program that
  // has several is under the first of them here.
  const std::array<Category, 11> categories{{
      {"Settings", "preferences-system", _("Settings")},
      {"Game", "applications-games", _("Games")},
      {"Development", "applications-development", _("Development")},
      {"Education", "applications-education", _("Education")},
      {"Science", "applications-science", _("Science")},
      {"Office", "applications-office", _("Office")},
      {"Graphics", "applications-graphics", _("Graphics")},
      {"AudioVideo", "applications-multimedia", _("Sound and Video")},
      {"Network", "applications-internet", _("Internet")},
      {"System", "applications-system", _("System")},
      {"Utility", "applications-utilities", _("Accessories")},
  }};
  std::array<std::vector<const App *>, std::tuple_size_v<decltype(categories)> + 1> sorted;
  for (const auto &[id, app] : apps.all()) {
    if (!app.listed) continue;
    const auto it = std::ranges::find_if(categories, [&](const Category &c) {
      return std::ranges::find(app.categories, c.key) != app.categories.end();
    });
    sorted[static_cast<std::size_t>(it - categories.begin())].push_back(&app);
  }
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    if (sorted[i].empty()) continue;
    std::ranges::sort(sorted[i], [](const App *a, const App *b) {
      return std::strcoll(a->name.c_str(), b->name.c_str()) < 0;
    });
    const bool other = i == categories.size();
    menu.begin(other ? _("Other") : categories[i].name,
               find_icon(other ? "applications-other" : categories[i].icon, kMenuIcon));
    for (const App *app : sorted[i]) {
      N_Image *icon = find_icon(app->icon, kMenuIcon);
      menu.add(app->name, [&run, app] { run(*app); }, icon ? icon : generic_icon(kMenuIcon));
    }
    menu.end();
  }
}

}  // namespace nde
