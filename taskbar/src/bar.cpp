// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "bar.hpp"

#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>
#include <langinfo.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <string_view>

#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"

namespace nde {

namespace {

constexpr int kHeight = 48;
constexpr int kPad = 4;
constexpr int kStartWidth = 48;
constexpr int kButton = 48, kMinButton = 24;
constexpr int kBetween = 4;
constexpr int kIcon = 24;
constexpr int kDesktopWidth = 12;
constexpr int kClockPad = 12;
constexpr double kMaxTick = 10;  // seconds: after a suspend the clock is soon right again

Bar *the_bar = nullptr;  // for NTK's global event handler, which takes no data

std::string format_time(const char *format, const std::tm &time) {
  std::array<char, 128> text{};
  // Not a literal, as each language orders a date its own way. strftime()
  // reads no arguments but the time, so a wrong format can do no harm.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  return {text.data(), std::strftime(text.data(), text.size(), format, &time)};
#pragma GCC diagnostic pop
}

// Whether people here write 3:00 PM or 15:00.
bool twelve_hours() {
  const std::string_view format = nl_langinfo(T_FMT);
  return format.find("%I") != std::string_view::npos ||
         format.find("%r") != std::string_view::npos ||
         format.find("%p") != std::string_view::npos;
}

// Four tiles, as on the start screen it is for.
class StartButton : public N_Button {
 public:
  using N_Button::N_Button;

 protected:
  void draw() override {
    N_Button::draw();
    constexpr int kTile = 8, kGap = 3, kRound = 2, kAll = 2 * kTile + kGap;
    const int left = x() + (w() - kAll) / 2, top = y() + (h() - kAll) / 2;
    n_color(N_Relief::color(Ntk::belowmouse() == this ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    for (const int row : {0, 1})
      for (const int column : {0, 1})
        n_rounded_rectf(left + column * (kTile + kGap), top + row * (kTile + kGap), kTile, kTile,
                        kRound);
  }
};

}  // namespace

// One program: pinned, running, or both.
class TaskButton : public N_Button {
 public:
  explicit TaskButton(std::string id) : N_Button(0, 0, kButton, kHeight), key(std::move(id)) {
    visible_focus(0);
    N_Relief::style(this, RELIEF_STYLE_QUIET);
  }

  void set(const App *app, std::vector<Task> tasks, xcb_window_t active, Tasks &source) {
    windows = std::move(tasks);
    app_id = app ? app->id : std::string();
    title = app ? app->name : windows.empty() ? key : windows.front().title;
    if (windows.size() == 1 && !windows[0].title.empty()) copy_tooltip(windows[0].title.c_str());
    else copy_tooltip(title.c_str());
    is_active = std::ranges::find(windows, active, &Task::window) != windows.end();
    attention = !is_active && std::ranges::any_of(windows, &Task::attention);
    // What runs is a key that stands up; the one in use is pressed.
    N_Relief::style(this, windows.empty() ? RELIEF_STYLE_QUIET : RELIEF_STYLE_KEY);
    value(is_active);
    if (!image()) load_icon(app, source);
    redraw();
  }

  const std::string key;
  std::string app_id;  // empty: no .desktop file tells about it
  std::string title;
  std::vector<Task> windows;
  bool is_active = false, attention = false;

 protected:
  void draw() override {
    N_Button::draw();
    if (windows.empty()) return;
    // The lights: a long one for the program in use, else one for each window.
    constexpr int kLight = 4, kLong = 16, kGap = 3, kMaxLights = 3, kFromBottom = 4;
    const int top = y() + h() - kFromBottom - kLight;
    n_color(N_Relief::color(attention   ? RELIEF_WARNING
                            : is_active ? RELIEF_ACCENT
                                        : RELIEF_TEXT_MUTED));
    if (is_active) {
      n_rounded_rectf(x() + (w() - kLong) / 2, top, kLong, kLight, kLight / 2);
      return;
    }
    const int count = std::min(static_cast<int>(windows.size()), kMaxLights);
    int left = x() + (w() - count * kLight - (count - 1) * kGap) / 2;
    for (int i = 0; i < count; ++i, left += kLight + kGap) n_pie(left, top, kLight, kLight, 0, 360);
  }

 private:
  void load_icon(const App *app, Tasks &source) {
    if (app) image(find_icon(app->icon, kIcon));
    if (!image() && !windows.empty()) {
      const IconPixels icon = source.icon(windows.front().window, kIcon);
      if (!icon.pixels.empty()) {
        const N_RGB_Image borrowed(icon.pixels.data(), icon.width, icon.height, 4);
        picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
        picture_->scale(kIcon, kIcon, 1, 1);
        image(picture_.get());
      }
    }
    if (!image()) image(generic_icon(kIcon));
    if (!image()) copy_label(title.substr(0, 1).c_str());
  }

  std::unique_ptr<N_RGB_Image> picture_;
};

Bar::Bar(std::function<void()> quit)
    : N_Shell_Window(800, kHeight),
      pins_(config_folders().empty() ? std::filesystem::path("taskbar.conf")
                                     : config_folders().front() / "nexo" / "taskbar.conf"),
      tasks_([this] { update(); }, std::move(quit)) {
  copy_label(_("Taskbar"));
  layer(TOP);
  edges(EDGE_BOTTOM | EDGE_LEFT | EDGE_RIGHT);
  reserve(kHeight);
  keyboard(KEYBOARD_NEVER);
  screen(0);
  color(N_Relief::color(RELIEF_PLANE));

  const auto prepare = [](N_Button *b) {
    b->visible_focus(0);
    N_Relief::style(b, RELIEF_STYLE_QUIET);
  };
  start_ = new StartButton(0, 0, kStartWidth, kHeight);
  prepare(start_);
  start_->copy_tooltip(_("Start"));
  start_->on([this] { open_start(); });
  clock_ = new N_Button(0, 0, 10, kHeight);
  prepare(clock_);
  clock_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  desktop_ = new N_Button(0, 0, kDesktopWidth, kHeight);
  prepare(desktop_);
  desktop_->copy_tooltip(_("Show the desktop"));
  desktop_->on([this] { tasks_.toggle_desktop(); });
  end();
  resizable(nullptr);

  load_apps();
  if (!pins_.load()) choose_first_pins();
  on_tick(this);
  update();
  the_bar = this;
  Ntk::add_handler(on_event);
}

Bar::~Bar() {
  the_bar = nullptr;
  Ntk::remove_handler(on_event);
  Ntk::remove_timeout(on_tick, this);
}

int Bar::on_event(int event) {
  // Another resolution or another monitor: take the place anew.
  if (event == NTK_SCREEN_CONFIGURATION_CHANGED && the_bar) the_bar->screen(0);
  return 0;
}

void Bar::load_apps() { apps_.load(data_folders(), AppContext::from_environment()); }

// On the first start: the user's own file manager, browser and terminal.
void Bar::choose_first_pins() {
  std::vector<std::string> ids;
  const auto add = [&](const std::string &id) {
    if (!id.empty() && std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
  };
  add(default_app("inode/directory", apps_));
  add(default_app("x-scheme-handler/https", apps_));
  if (const App *terminal = apps_.with_category("TerminalEmulator")) add(terminal->id);
  if (!pins_.set(std::move(ids))) Ntk::warning("cannot write the taskbar's configuration");
}

void Bar::update() {
  if (menu_open_) {
    update_later_ = true;
    return;
  }
  struct Entry {
    std::string key;
    const App *app = nullptr;
    std::vector<Task> tasks;
  };
  std::vector<Entry> entries;
  for (const std::string &id : pins_.ids())
    if (const App *app = apps_.get(id)) entries.push_back({id, app, {}});
  for (const Task &task : tasks_.all()) {
    if (task.skip) continue;
    const App *app = apps_.of_window(task.names);
    // Without a known program, by class; without a class each on its own.
    std::string key = app ? app->id : task.names[1];
    if (key.empty()) key = std::to_string(task.window);
    auto it = std::ranges::find(entries, key, &Entry::key);
    if (it == entries.end()) it = entries.insert(entries.end(), {key, app, {}});
    it->tasks.push_back(task);
  }

  std::vector<TaskButton *> old = std::move(buttons_);
  buttons_.clear();
  for (Entry &entry : entries) {
    const auto it = std::ranges::find(old, entry.key, &TaskButton::key);
    TaskButton *button = nullptr;
    if (it != old.end()) {
      button = *it;
      old.erase(it);
    } else {
      begin();
      button = new TaskButton(entry.key);
      end();
      button->on([this, button] { press(*button); });
    }
    button->set(entry.app, std::move(entry.tasks), tasks_.active(), tasks_);
    buttons_.push_back(button);
  }
  for (TaskButton *button : old) {
    button->hide();
    Ntk::delete_widget(button);  // later: it may be the one that was pressed
  }
  arrange();
  redraw();
}

void Bar::arrange() {
  if (!desktop_) return;  // still being made
  const int height = h() - 2 * kPad;
  start_->resize(kPad, kPad, kStartWidth, height);
  int right = w() - kDesktopWidth - 2;
  desktop_->resize(right, kPad, kDesktopWidth, height);
  n_font(clock_->labelfont(), clock_->labelsize());
  int width = 0, text_height = 0;
  n_measure(clock_->label() ? clock_->label() : "", width, text_height, 0);
  width += 2 * kClockPad;
  right -= width + kBetween;
  clock_->resize(right, kPad, width, height);

  int left = kPad + kStartWidth + kBetween;
  const auto count = static_cast<int>(buttons_.size());
  if (count == 0) return;
  const int button = std::clamp((right - left) / count - kBetween, kMinButton, kButton);
  for (TaskButton *b : buttons_) {
    // Those that don't fit even when narrow; a real screen has room for over 40.
    if (left + button > right) b->hide();
    else b->show();
    b->resize(left, kPad, button, height);
    left += button + kBetween;
  }
}

void Bar::resize(int x, int y, int w, int h) {
  N_Shell_Window::resize(x, y, w, h);
  arrange();
}

void Bar::draw() {
  N_Shell_Window::draw();
  n_color(N_Relief::color(RELIEF_LINE));
  n_xyline(0, 0, w() - 1);
}

void Bar::press(TaskButton &button) {
  const int mouse = Ntk::event_button();
  const App *app = apps_.get(button.app_id);
  if (mouse == NTK_RIGHT_MOUSE) return open_context(button);
  if (button.windows.empty() || mouse == NTK_MIDDLE_MOUSE) {
    if (app) start(*app);
    return;
  }
  if (button.windows.size() > 1) return open_windows(button);
  const xcb_window_t w = button.windows[0].window;
  if (button.is_active) tasks_.minimize(w);
  else tasks_.activate(w);
}

void Bar::open_windows(TaskButton &button) {
  Menu menu;
  for (const Task &task : button.windows)
    menu.add(task.title.empty() ? button.title : task.title,
             [this, w = task.window] { tasks_.activate(w); });
  show_menu(menu, button);
}

void Bar::open_context(TaskButton &button) {
  Menu menu;
  if (const App *app = apps_.get(button.app_id)) {
    menu.add(app->name, [this, id = app->id] {
      if (const App *now = apps_.get(id)) start(*now);
    }, find_icon(app->icon, kMenuIcon));
    menu.divider();
    menu.add(pins_.contains(app->id) ? _("Remove from the taskbar") : _("Keep on the taskbar"),
             [this, id = app->id] {
               if (!pins_.toggle(id)) Ntk::warning("cannot write the taskbar's configuration");
               update_later_ = true;
             });
  }
  if (!button.windows.empty()) {
    std::vector<xcb_window_t> windows;
    for (const Task &task : button.windows) windows.push_back(task.window);
    menu.add(windows.size() == 1 ? _("Close the window") : _("Close all windows"),
             [this, windows] {
               for (const xcb_window_t w : windows) tasks_.close(w);
             });
  }
  show_menu(menu, button);
}

void Bar::open_start() {
  load_apps();  // programs may have been installed since
  update();
  Menu menu;
  const std::function<void(const App &)> run = [this](const App &app) { start(app); };
  add_programs(menu, apps_, run);
  show_menu(menu, *start_);
}

void Bar::show_menu(Menu &menu, const N_Widget &at) {
  menu_open_ = true;
  menu.show(at);
  menu_open_ = false;
  if (update_later_) {
    update_later_ = false;
    update();
  }
}

void Bar::start(const App &app) {
  std::vector<std::string> command = app.command;
  if (app.terminal) {
    const App *terminal = apps_.with_category("TerminalEmulator");
    if (!terminal) return n_alert(_("There is no terminal to run %s in."), app.name.c_str());
    std::vector<std::string> whole = terminal->command;
    whole.emplace_back("-e");
    whole.insert(whole.end(), command.begin(), command.end());
    command = std::move(whole);
  }
  if (const int error = launch(command, app.folder))
    n_alert(_("%s could not be started: %s"), app.name.c_str(), std::strerror(error));
}

void Bar::on_tick(void *data) {
  auto *self = static_cast<Bar *>(data);
  self->tick();
  const double left = 60 - static_cast<double>(std::time(nullptr) % 60);
  Ntk::add_timeout(std::min(left, kMaxTick), on_tick, data);
}

void Bar::tick() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  tzset();  // the user may have travelled
  if (!localtime_r(&now, &local)) return;
  const std::string text =
      format_time(twelve_hours() ? "%I:%M %p" : "%H:%M", local) + "\n" + format_time("%x", local);
  if (text == time_) return;
  time_ = text;
  clock_->copy_label(text.c_str());
  // TRANSLATORS: a date for strftime(3), such as "Sunday, December 27, 2026"
  clock_->copy_tooltip(format_time(_("%A, %B %e, %Y"), local).c_str());
  arrange();
  redraw();
}

}  // namespace nde
