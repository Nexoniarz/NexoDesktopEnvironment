// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "bar.hpp"

#include <NTK/N_Calendar.H>
#include <NTK/N_Popover.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <langinfo.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string_view>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "menus.hpp"
#include "text.hpp"
#include "tray.hpp"

namespace nde {

namespace {

constexpr int kHeight = 48, kSmallHeight = 36;
constexpr int kPad = 4;
constexpr int kButton = 48, kSmallButton = 36, kMinButton = 24;
constexpr int kBetween = 4;
constexpr int kIcon = 24, kSmallIcon = 18;
constexpr int kDragStart = 8;        // pixels until a press is a drag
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

// NTK takes the keyboard with the time of its last event. The key went to
// NexoWM, and with an older time the server refuses.
void take_time(xcb_timestamp_t time) {
  const auto ahead = static_cast<std::int32_t>(time - static_cast<xcb_timestamp_t>(n_event_time));
  if (time != XCB_CURRENT_TIME && ahead > 0) n_event_time = time;
}

constexpr const char *kSettingsProgram = "org.nexodesktop.Settings.desktop";

}  // namespace

// The network and the sound as they are, and the way to the quick settings.
class StatusButton : public N_Button {
 public:
  explicit StatusButton(std::function<Sources *()> sources)
      : N_Button(0, 0, 10, kHeight), sources_(std::move(sources)) {
    refresh();
  }

  void refresh() {
    icons_.clear();
    std::string tip = _("Quick settings");
    if (const Sources *s = sources_()) {
      const auto add = [this](const std::string &name) {
        if (N_Image *icon = find_icon(name, kStatusIcon)) icons_.push_back({icon, {}});
      };
      const auto add_first = [this](const std::vector<const char *> &names, unsigned colour, std::string text) {
        for (const char *name : names)
          if (N_Image *icon = first_icon({name}, kStatusIcon, colour)) {
            icons_.push_back({icon, std::move(text)});
            return;
          }
      };
      constexpr std::size_t kMostBatteries = 2;  // all of them are in the panel
      const std::vector<Battery> batteries = s->batteries.all();
      for (std::size_t i = 0; i < batteries.size(); ++i) {
        const Battery &b = batteries[i];
        if (i < kMostBatteries)
          add_first(battery_icons(b), b.low ? N_Relief::color(RELIEF_DANGER) : 0, std::to_string(b.percent) + "%");
        tip += "\n" + battery_name(b) + ": " + battery_text(b);
      }
      if (const auto &users = s->camera.users(); !users.empty()) {
        add_first({"camera-web-symbolic", "camera-video-symbolic"}, N_Relief::color(RELIEF_DANGER), {});
        tip += "\n" + format(_("Uses the camera: %s"), names(users));
      }
      if (const Sound::Microphone mic = s->sound.state().microphone; !mic.users.empty()) {
        if (mic.muted) add_first({"microphone-disabled-symbolic", "microphone-sensitivity-muted-symbolic"}, 0, {});
        else add_first({"audio-input-microphone-symbolic"}, N_Relief::color(RELIEF_DANGER), {});
        tip += "\n" + format(_("Uses the microphone: %s"), names(mic.users));
      }
      if (s->bluetooth.available() && s->bluetooth.on())
        add_first({"bluetooth-active-symbolic", "bluetooth-symbolic"}, 0, {});
      if (s->network.available()) {
        add(network_icon(s->network));
        tip += "\n" + network_text(s->network);
      }
      if (const Sound::State sound = s->sound.state(); sound.available) {
        add(sound_icon(sound));
        tip += "\n" + (sound.muted ? std::string(_("Sound (muted)"))
                                   : format(_("Sound: %d%%"), sound.percent));
      }
    }
    if (icons_.empty())
      if (N_Image *icon = find_icon("emblem-system-symbolic", kStatusIcon)) icons_.push_back({icon, {}});
    copy_tooltip(tip.c_str());
  }

  int wanted_width() const {
    int width = kSpace;
    for (const Sign &sign : icons_) width += kStatusIcon + kSpace + text_width(sign.text);
    return std::max(width, kStatusIcon + 2 * kSpace);
  }

  int handle(int event) override {
    if (event == NTK_MOUSEWHEEL)
      if (Sources *s = sources_()) {
        constexpr int kStep = 5;
        s->sound.set_percent(s->sound.state().percent - Ntk::event_dy() * kStep);
        return 1;
      }
    return N_Button::handle(event);
  }

 protected:
  void draw() override {
    N_Button::draw();
    int at = x() + kSpace;
    const int sink = value() ? 1 : 0;
    for (const Sign &sign : icons_) {
      sign.icon->draw(at, y() + (h() - sign.icon->h()) / 2 + sink);
      at += kStatusIcon;
      if (const int width = text_width(sign.text); width > 0) {
        n_color(N_Relief::color(RELIEF_TEXT));
        n_draw(sign.text.c_str(), at + kTextGap, y() + sink, width, h(), NTK_ALIGN_LEFT, nullptr, 0);
        at += width;
      }
      at += kSpace;
    }
  }

 private:
  static constexpr int kStatusIcon = 18, kSpace = 8, kTextGap = 4;
  struct Sign {
    N_Image *icon;     // kept by find_icon()
    std::string text;  // beside it
  };

  static int text_width(const std::string &text) {
    if (text.empty()) return 0;
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    return kTextGap + static_cast<int>(std::ceil(n_width(text.c_str())));
  }
  static std::string names(const std::vector<std::string> &users) {
    std::string out;
    for (const std::string &user : users) out += (out.empty() ? "" : ", ") + printable(user);
    return out;
  }

  std::function<Sources *()> sources_;
  std::vector<Sign> icons_;
};

// One program: pinned, running, or both.
class TaskButton : public N_Button {
 public:
  explicit TaskButton(std::string id) : N_Button(0, 0, kButton, kHeight), key(std::move(id)) {
    visible_focus(0);
    N_Relief::style(this, RELIEF_STYLE_QUIET);
  }

  void set(const App *app, std::vector<Task> tasks, xcb_window_t active, Tasks &source,
           int icon_size) {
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
    if (!image() || icon_size != size_) {
      size_ = icon_size;
      image(nullptr);
      load_icon(app, source);
    }
    redraw();
  }

  const std::string key;
  std::string app_id;  // empty: no .desktop file tells about it
  std::string title;
  std::vector<Task> windows;
  bool is_active = false, attention = false;
  bool pinned = false;

  int handle(int event) override {
    switch (event) {
      case NTK_PUSH:
        pushed_at_ = Ntk::event_x();
        dragged_ = false;
        break;
      case NTK_DRAG:
        if (!pinned || !Ntk::event_button1()) break;
        if (!dragged_ && std::abs(Ntk::event_x() - pushed_at_) < kDragStart) break;
        dragged_ = true;
        if (auto *bar = dynamic_cast<Bar *>(window())) bar->drag(*this, Ntk::event_x());
        return 1;
      case NTK_RELEASE:
        if (!dragged_) break;
        dragged_ = false;
        value(is_active);  // it was moved, not pressed
        if (auto *bar = dynamic_cast<Bar *>(window())) bar->save_settings();
        return 1;
      default: break;
    }
    return N_Button::handle(event);
  }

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
    if (app) image(find_icon(app->icon, size_));
    if (!image() && !windows.empty()) {
      const IconPixels icon = source.icon(windows.front().window, size_);
      if (!icon.pixels.empty()) {
        const N_RGB_Image borrowed(icon.pixels.data(), icon.width, icon.height, 4);
        picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
        picture_->scale(size_, size_, 1, 1);
        image(picture_.get());
      }
    }
    if (!image()) image(generic_icon(size_));
    if (!image()) copy_label(title.substr(0, 1).c_str());
  }

  std::unique_ptr<N_RGB_Image> picture_;
  int size_ = 0;
  int pushed_at_ = 0;
  bool dragged_ = false;
};

Bar::Bar(std::function<void()> quit)
    : N_Shell_Window(800, kHeight),
      settings_(config_file("taskbar.conf")),
      tasks_([this] { update(); }, std::move(quit),
             [this] {
               take_time(tasks_.asked_at());
               open_start();
             },
             [this] {
               take_time(tasks_.asked_at());
               open_quick();
             }) {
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
  start_ = new StartButton(0, 0, kButton, kHeight);
  prepare(start_);
  start_->copy_tooltip(_("Start"));
  start_->on([this] {
    if (Ntk::event_button() == NTK_RIGHT_MOUSE) open_start_menu();
    else open_start();
  });
  tray_ = new Tray([this] {
    arrange();
    redraw();
  });
  status_ = new StatusButton([this] { return sources_.get(); });
  prepare(status_);
  status_->on([this] { open_quick(); });
  clock_ = new N_Button(0, 0, 10, kHeight);
  prepare(clock_);
  clock_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  clock_->on([this] { open_calendar(); });
  desktop_ = new N_Button(0, 0, kDesktopWidth, kHeight);
  prepare(desktop_);
  desktop_->copy_tooltip(_("Show the desktop"));
  desktop_->on([this] { tasks_.toggle_desktop(); });
  end();
  resizable(nullptr);

  load_apps();
  if (!settings_.load()) choose_first_pins();
  start_screen_ = std::make_unique<StartScreen>(
      apps_, config_file("start.conf"),
      StartScreen::Host{
          .start = [this](const App &app) { start(app, app.command); },
          .add_actions = [this](const App &app, Menu &menu) { add_actions(app, menu); },
          .add_power = [this](Menu &menu) { power_.add_to(menu); },
          .shown = [this] {
            tasks_.fullscreen(static_cast<xcb_window_t>(n_xid(start_screen_.get())));
          }});
  sources_ = std::make_unique<Sources>([this] { sources_changed(); });
  media_keys_ = std::make_unique<MediaKeys>(*sources_);
  if (settings_.small) set_small(true);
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

void Bar::open() {
  show();
  take_shape();
  tray_->open(static_cast<xcb_window_t>(n_xid(this)));
}

int Bar::on_event(int event) {
  // Another resolution or another monitor: take the place anew.
  if (event == NTK_SCREEN_CONFIGURATION_CHANGED && the_bar) {
    the_bar->screen(0);
    the_bar->start_screen_->screen(0);
  }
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
  if (const App *terminal = terminal_app(apps_)) add(terminal->id);
  settings_.pinned = std::move(ids);
  save_settings();
}

void Bar::save_settings() const {
  if (!settings_.save()) Ntk::warning("cannot write the taskbar's configuration");
}

void Bar::update() {
  if (start_screen_) start_screen_->active_window(tasks_.active());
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
  for (const std::string &id : settings_.pinned)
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
    button->set(entry.app, std::move(entry.tasks), tasks_.active(), tasks_,
                settings_.small ? kSmallIcon : kIcon);
    button->pinned = settings_.contains(entry.key);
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
  const int full = settings_.small ? kSmallButton : kButton;
  const int height = h() - 2 * kPad;
  constexpr int kRoundEnd = 6;  // more room beside round corners
  const int edge = floating_ ? kRoundEnd : 0;
  start_->resize(kPad + edge, kPad, full, height);
  int right = w() - kDesktopWidth - 2 - edge;
  desktop_->resize(right, kPad, kDesktopWidth, height);
  n_font(clock_->labelfont(), clock_->labelsize());
  int width = 0, text_height = 0;
  n_measure(clock_->label() ? clock_->label() : "", width, text_height, 0);
  width += 2 * kClockPad;
  right -= width + kBetween;
  clock_->resize(right, kPad, width, height);
  right -= status_->wanted_width() + kBetween;
  status_->resize(right, kPad, status_->wanted_width(), height);
  right -= tray_->wanted_width() + kBetween;
  tray_->arrange(right, kPad, height);
  programs_end_ = right;

  int left = kPad + edge + full + kBetween;
  const auto count = static_cast<int>(buttons_.size());
  if (count == 0) return;
  const int button = std::clamp((right - left) / count - kBetween, kMinButton, full);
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
  take_shape();
}

void Bar::draw() {
  N_Shell_Window::draw();
  if (floating_) return;  // its shadow sets it apart
  n_color(N_Relief::color(RELIEF_LINE));
  n_xyline(0, 0, w() - 1);
}

int Bar::handle(int event) {
  if (N_Shell_Window::handle(event)) return 1;
  // Beside the buttons.
  if (event == NTK_PUSH) return 1;
  if (event == NTK_RELEASE && Ntk::event_button() == NTK_RIGHT_MOUSE) {
    open_settings();
    return 1;
  }
  return 0;
}

void Bar::set_small(bool small) {
  settings_.small = small;
  take_place();
  update_later_ = true;
  tick();
}

void Bar::set_floating(bool floating) {
  if (std::exchange(floating_, floating) == floating) return take_shape();  // the corners may be new
  take_place();
  arrange();
  redraw();
}

void Bar::take_place() {
  constexpr int kRoom = 8;
  const int height = settings_.small ? kSmallHeight : kHeight;
  size(w(), height);
  if (floating_) gap(kRoom, 0, kRoom, kRoom);
  else gap(0);
  reserve(height);
}

void Bar::take_shape() {
  round_window(*this, floating_ ? N_Relief::radius(RELIEF_RADIUS_PLANE) : 0,
               floating_ ? Height::Panel : Height::Flat);
}

void Bar::drag(TaskButton &button, int x) {
  // Among the pinned ones, which come first.
  const auto pinned = static_cast<int>(std::ranges::count_if(buttons_, &TaskButton::pinned));
  if (pinned < 2) return;
  const int from = buttons_.front()->x(), step = button.w() + kBetween;
  const int to = std::clamp((x - from) / step, 0, pinned - 1);
  const auto at = std::ranges::find(buttons_, &button);
  if (at == buttons_.end() || at - buttons_.begin() == to) return;
  // In the settings there may be programs that aren't installed now, so the
  // place there is that of the button it goes to.
  const std::string goal = buttons_[static_cast<std::size_t>(to)]->key;
  const auto place = std::ranges::find(settings_.pinned, goal) - settings_.pinned.begin();
  settings_.move(button.key, static_cast<std::size_t>(place));
  buttons_.erase(at);
  buttons_.insert(buttons_.begin() + to, &button);
  arrange();
  redraw();
}

void Bar::press(TaskButton &button) {
  const int mouse = Ntk::event_button();
  const App *app = apps_.get(button.app_id);
  if (mouse == NTK_RIGHT_MOUSE) return open_context(button);
  if (button.windows.empty() || mouse == NTK_MIDDLE_MOUSE) {
    if (app) start(*app, app->command);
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

// The program's own ways to start, and whether it is kept on the taskbar.
void Bar::add_actions(const App &app, Menu &menu) {
  for (const AppAction &action : app.actions)
    menu.add(action.name, [this, id = app.id, command = action.command] {
      if (const App *now = apps_.get(id)) start(*now, command);
    });
  if (!app.actions.empty()) menu.divider();
  menu.add(app.name, [this, id = app.id] { start_id(id); }, find_icon(app.icon, kMenuIcon));
  menu.add(settings_.contains(app.id) ? _("Remove from the taskbar") : _("Keep on the taskbar"),
           [this, id = app.id] {
             settings_.toggle(id);
             save_settings();
             update_later_ = true;
             if (!menu_open_) update();
           });
}

void Bar::open_context(TaskButton &button) {
  Menu menu;
  if (const App *app = apps_.get(button.app_id)) add_actions(*app, menu);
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
  if (menu_open_ || Ntk::grab()) return;
  if (!start_screen_->shown()) load_apps();  // programs may have been installed since
  start_screen_->toggle();
}

// What one needs quickly, without the start screen.
void Bar::open_start_menu() {
  load_apps();
  Menu menu;
  const auto add = [&](const std::string &id) {
    if (const App *app = apps_.get(id))
      menu.add(app->name, [this, id] { start_id(id); }, find_icon(app->icon, kMenuIcon));
  };
  add(default_app("inode/directory", apps_));
  if (const App *app = terminal_app(apps_)) add(app->id);
  if (const App *app = apps_.with_category("Monitor")) add(app->id);
  menu.divider();
  for (const auto &[name, list] : programs_by_category(apps_)) {
    menu.begin(name, nullptr);
    for (const App *app : list) add(app->id);
    menu.end();
  }
  menu.divider();
  menu.add(_("Show the desktop"), [this] { tasks_.toggle_desktop(); });
  menu.divider();
  power_.add_to(menu);
  show_menu(menu, *start_);
}

void Bar::open_quick() {
  if (menu_open_) return;
  if (!quick_) {
    N_Group::current(nullptr);
    std::function<void(const std::string &)> settings;
    load_apps();
    if (apps_.get(kSettingsProgram))
      settings = [this](const std::string &page) { open_settings_program(page); };
    quick_ = std::make_unique<QuickPanel>(
        *sources_, QuickPanel::Host{.open_settings = std::move(settings),
                                    .add_power = [this](Menu &menu) { power_.add_to(menu); }});
    quick_->closed.connect([this] { pass_click(status_); });
  }
  if (!quick_->shown() && Ntk::grab()) return;  // a menu is open
  quick_->toggle(*status_);
}

// The settings program is told which page: --page=network, bluetooth...
void Bar::open_settings_program(const std::string &page) {
  const App *app = apps_.get(kSettingsProgram);
  if (!app) return;
  std::vector<std::string> command = app->command;
  if (!page.empty()) command.push_back("--page=" + page);
  start(*app, command);
}

void Bar::sources_changed() {
  if (sources_) battery_alert_.look(sources_->batteries.all());
  if (!sources_) return;  // the first ones are still being made
  const SettingsClient &settings = sources_->settings;
  set_floating(settings.available() && settings.on(kTaskbarFloats));
  status_->refresh();
  arrange();
  redraw();
  if (quick_) quick_->refresh();
}

// A popover takes the click that closes it. When that was on the bar it goes to
// what is there, or each button would need two; but not to the one that had
// opened it, which would open it again.
void Bar::pass_click(const N_Widget *anchor) {
  if (Ntk::event() != NTK_PUSH || Ntk::grab()) return;
  const int x = Ntk::event_x_root() - x_root(), y = Ntk::event_y_root() - y_root();
  if (x < 0 || y < 0 || x >= w() || y >= h()) return;
  if (x >= anchor->x() && x < anchor->x() + anchor->w()) return;
  Ntk::e_x = x;
  Ntk::e_y = y;
  Ntk::handle(NTK_PUSH, this);
}

void Bar::open_calendar() {
  if (!calendar_) {
    constexpr int kSide = 300, kEdge = 12;
    calendar_ = std::make_unique<N_Popover>(kSide + 2 * kEdge, kSide + 2 * kEdge);
    new N_Calendar(kEdge, kEdge, kSide, kSide);
    calendar_->end();
    calendar_->closed.connect([this] { pass_click(clock_); });
  }
  if (calendar_->shown()) return calendar_->close();
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local))
    if (auto *days = dynamic_cast<N_Calendar *>(calendar_->child(0)))
      days->show_month(local.tm_year + 1900, local.tm_mon + 1);
  calendar_->popup(clock_);
}

void Bar::open_settings() {
  Menu menu;
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_work_area(x, y, width, height, screen_num());
  const double scale = Ntk::screen_scale(screen_num());
  const auto pixels = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
  const Tasks::Area area{pixels(x), pixels(y), pixels(width), pixels(height)};
  menu.add(_("Cascade windows"),
           [&] { tasks_.arrange(Tasks::Arrangement::Cascade, area); });
  menu.add(_("Stack windows"), [&] { tasks_.arrange(Tasks::Arrangement::Stacked, area); });
  menu.add(_("Windows side by side"),
           [&] { tasks_.arrange(Tasks::Arrangement::SideBySide, area); });
  menu.add(_("Show the desktop"), [this] { tasks_.toggle_desktop(); });
  menu.divider();
  if (const App *monitor = apps_.with_category("Monitor")) {
    menu.add(monitor->name, [this, id = monitor->id] { start_id(id); },
             find_icon(monitor->icon, kMenuIcon));
    menu.divider();
  }
  menu.add_check(_("Small buttons"), settings_.small, [this] {
    set_small(!settings_.small);
    save_settings();
  });
  if (sources_->settings.available())
    menu.add_check(_("Floating taskbar"), floating_,
                   [this] { sources_->settings.set(kTaskbarFloats, !floating_); });
  if (apps_.get(kSettingsProgram)) {
    menu.divider();
    menu.add(_("Personalize…"), [this] { open_settings_program("appearance"); });
  }
  show_menu_at(menu, Ntk::event_x());  // where the pointer is
}

void Bar::show_menu(Menu &menu, const N_Widget &at) { show_menu_at(menu, at.x()); }

void Bar::show_menu_at(Menu &menu, int x) {
  menu_open_ = true;
  menu.show(x, h());
  menu_open_ = false;
  if (std::exchange(update_later_, false)) update();
}

void Bar::start_id(const std::string &id) {
  if (const App *app = apps_.get(id)) start(*app, app->command);
}

void Bar::start(const App &app, const std::vector<std::string> &wanted) {
  std::vector<std::string> command = wanted;
  if (app.terminal) {
    const App *terminal = terminal_app(apps_);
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
      format_time(twelve_hours() ? "%I:%M %p" : "%H:%M", local) +
      (settings_.small ? "" : "\n" + format_time("%x", local));
  if (text == time_) return;
  time_ = text;
  if (quick_) quick_->refresh();
  clock_->copy_label(text.c_str());
  // TRANSLATORS: a date for strftime(3), such as "Sunday, December 27, 2026"
  clock_->copy_tooltip(format_time(_("%A, %B %e, %Y"), local).c_str());
  arrange();
  redraw();
}

}  // namespace nde
