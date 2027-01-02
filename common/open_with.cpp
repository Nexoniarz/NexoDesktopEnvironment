// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "open_with.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_Check_Button.H>
#include <NTK/N_Data_View.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Flex.H>
#include <NTK/N_Model.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Return_Button.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

#include "entries.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"
#include "quit_signals.hpp"
#include "run_app.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kWidth = 480, kHeight = 560, kEdge = 20, kGap = 12;
constexpr int kRow = 40, kIcon = 24;

bool by_name(const App *a, const App *b) { return std::strcoll(a->name.c_str(), b->name.c_str()) < 0; }

bool opens(const App &app, const std::string &type) { return std::ranges::find(app.types, type) != app.types.end(); }

void start(const Apps &apps, const App &app, const std::vector<std::filesystem::path> &files) {
  for (const auto &file : files) run_app(apps, app, split_command(app.exec, app, app.file, file.string()));
}

class ProgramModel : public N_Model {
 public:
  int rows() const override { return static_cast<int>(shown_.size()); }
  std::string text(int row, int) const override { return printable(at(row).name); }
  N_Image *image(int row, int) const override {
    N_Image *icon = find_icon(at(row).icon, kIcon);
    return icon ? icon : generic_icon(kIcon);
  }
  const App &at(int row) const { return *shown_.at(static_cast<std::size_t>(row)); }
  void show(std::vector<const App *> programs) {
    shown_ = std::move(programs);
    reset();
  }

 private:
  std::vector<const App *> shown_;
};

class ProgramChooser : public N_Double_Window {
 public:
  ProgramChooser(const Apps &apps, const std::string &type, const std::string &type_name, const char *program, bool asks_always, bool always)
      : N_Double_Window(kWidth, kHeight) {
    copy_label(_("Choose a program"));
    xclass(program);
    set_modal();
    callback([](N_Widget *window, void *) { window->hide(); });
    for (const auto &[id, app] : apps.all())
      if (app.listed && app.for_us && !app.command.empty()) all_.push_back(&app);
    // Those that say that they open such files come first.
    std::ranges::sort(all_, [&type](const App *a, const App *b) {
      const bool first = opens(*a, type), second = opens(*b, type);
      return first != second ? first : by_name(a, b);
    });

    auto *page = new N_Column(kGap);
    page->margin(kEdge);
    new N_Text(nde::format(_("For files of the type: %s"), printable(type_name)).c_str());
    search_ = new N_Search_Input(0, 0, 0, 0);
    search_->placeholder(_("Search programs"));
    search_->when(NTK_WHEN_CHANGED);
    search_->on([this] { fill(); });
    list_ = new N_Data_View(0, 0, 0, 0);
    list_->column("");
    list_->row_height(kRow);
    list_->empty_text(_("Nothing found"));
    list_->activated.connect([this](int) { accept(); });
    page->grow(list_);
    if (asks_always) {
      always_ = new N_Check_Button(0, 0, 0, 0);
      always_->copy_label(_("Always open files of this type with it"));
      always_->value(always ? 1 : 0);
    }
    auto *keys = new N_Row;
    keys->space();
    auto *no = new N_Button(0, 0, 0, 0);
    no->copy_label(_("Cancel"));
    no->on([this] { hide(); });
    auto *yes = new N_Return_Button(0, 0, 0, 0);
    yes->copy_label(asks_always ? _("Open") : _("Use it"));
    yes->on([this] { accept(); });
    keys->end();
    page->end();
    end();
    content(page);
    resizable(page);
    fit_to_screen(*this);
    list_->model(&model_);
    fill();
  }
  ~ProgramChooser() override { list_->model(nullptr); }
  ProgramChooser(const ProgramChooser &) = delete;
  ProgramChooser &operator=(const ProgramChooser &) = delete;

  // nullptr when the user has thought better of it.
  const App *run() {
    show();
    search_->take_focus();
    run_dialog(*this);
    return chosen_;
  }
  bool always() const { return !always_ || always_->value() != 0; }

  int handle(int event) override {
    // While one types a name the arrows go through the list.
    const int key = Ntk::event_key();
    const bool steps = key == NTK_Up || key == NTK_Down;
    if (event == NTK_KEYBOARD && steps && Ntk::focus() == search_ && model_.rows() > 0) {
      list_->value(std::clamp(list_->value() + (key == NTK_Down ? 1 : -1), 0, model_.rows() - 1));
      return 1;
    }
    return N_Double_Window::handle(event);
  }

 private:
  void fill() {
    const std::string wanted = plain(search_->value());
    std::vector<const App *> found;
    std::ranges::copy_if(all_, std::back_inserter(found), [&wanted](const App *app) { return plain(app->name).find(wanted) != std::string::npos; });
    model_.show(std::move(found));
    list_->value(model_.rows() > 0 ? 0 : -1);
  }
  void accept() {
    if (list_->value() < 0 || list_->value() >= model_.rows()) return;
    chosen_ = &model_.at(list_->value());
    hide();
  }

  ProgramModel model_;
  std::vector<const App *> all_;
  N_Search_Input *search_ = nullptr;
  N_Data_View *list_ = nullptr;
  N_Check_Button *always_ = nullptr;
  const App *chosen_ = nullptr;
};

}  // namespace

std::vector<const App *> openers(const Apps &apps, const std::string &type) {
  std::vector<const App *> out;
  for (const auto &[id, app] : apps.all())
    if (app.listed && app.for_us && !app.command.empty() && opens(app, type)) out.push_back(&app);
  std::ranges::sort(out, by_name);
  if (const App *own = app_for_type(type, apps)) {  // also one that doesn't say so itself
    std::erase(out, own);
    out.insert(out.begin(), own);
  }
  return out;
}

void add_open_with(Menu &menu, const Apps &apps, const MimeTypes &types, const OpenWith &what) {
  std::vector<const App *> able = openers(apps, what.type);
  std::erase_if(able, [&what](const App *app) { return app->id == what.without; });
  menu.begin(_("Open with"), first_icon({"system-run-symbolic"}, kMenuIcon));
  for (const App *app : able)
    menu.add(printable(app->name), [&apps, app, files = what.files] { start(apps, *app, files); }, find_icon(app->icon, kMenuIcon));
  menu.divider();
  menu.add(_("Another program…"), "view-app-grid-symbolic", [&apps, &types, what] { choose_program(apps, types, what, false); });
  menu.add(_("Change the default program…"), "emblem-default-symbolic", [&apps, &types, what] {
    OpenWith only = what;
    only.files.clear();
    choose_program(apps, types, only, true);
  });
  menu.end();
}

bool choose_program(const Apps &shared, const MimeTypes &types, const OpenWith &what, bool always) {
  const Apps apps = shared;  // the other may be read again while the window is open
  N_Group::current(nullptr);
  ProgramChooser chooser(apps, what.type, types.name_of(what.type, AppContext::from_environment().locale), what.program, !what.files.empty(), always);
  const App *chosen = chooser.run();
  if (!chosen) return false;
  if (chooser.always() && !set_default_app({what.type}, chosen->id))
    n_alert("%s", _("The choice can't be saved."));
  start(apps, *chosen, what.files);
  return true;
}

}  // namespace nde
