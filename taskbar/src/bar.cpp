// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "bar.hpp"

#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>
#include <langinfo.h>

#include <algorithm>
#include <chrono>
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
#include "times.hpp"
#include "tray.hpp"

namespace nde {

namespace {

constexpr int kPad = 4;
constexpr int kMinButton = 24;
constexpr int kBetween = 4;
constexpr int kIcon = 24, kSmallIcon = 18;
constexpr int kDesktopWidth = 12;
constexpr int kClockPad = 12;
constexpr double kMaxTick = 10;  // seconds: after a suspend the clock is soon right again

Bar *the_bar = nullptr;  // for NTK's global event handler, which takes no data

// NTK takes the keyboard with the time of its last event. The key went to
// NexoWM, and with an older time the server refuses.
void take_time(xcb_timestamp_t time) {
  const auto ahead = static_cast<std::int32_t>(time - static_cast<xcb_timestamp_t>(n_event_time));
  if (time != XCB_CURRENT_TIME && ahead > 0) n_event_time = time;
}

constexpr const char *kSettingsProgram = "org.nexodesktop.Settings.desktop";

}  // namespace

Bar::Bar(std::function<void()> quit)
    : N_Shell_Window(800, BarPlace::kThick),
      settings_(config_file("taskbar.conf")),
      tasks_([this] { update(); }, std::move(quit),
             [this] {
               take_time(tasks_.asked_at());
               open_start();
             },
             [this] {
               take_time(tasks_.asked_at());
               open_quick();
             }),
      weather_([this] { weather_changed(); }) {
  copy_label(_("Taskbar"));
  layer(TOP);
  keyboard(KEYBOARD_NEVER);
  screen(0);
  color(N_Relief::color(RELIEF_PLANE));

  const auto prepare = [](N_Button *b) {
    b->visible_focus(0);
    N_Relief::style(b, RELIEF_STYLE_QUIET);
  };
  start_ = new StartButton(0, 0, 10, 10);
  prepare(start_);
  start_->copy_tooltip(_("Start"));
  start_->on([this] {
    if (Ntk::event_button() == NTK_RIGHT_MOUSE) return open_start_menu();
    if (!start_screen_->shown()) stay_over_start();
    open_start();
  });
  tray_ = new Tray([this] {
    arrange();
    redraw();
  });
  status_ = new StatusButton([this] { return sources_.get(); });
  prepare(status_);
  status_->on([this] { open_quick(); });
  weather_button_ = new WeatherButton;
  prepare(weather_button_);
  weather_button_->on([this] { open_weather(); });
  weather_button_->hide();
  music_button_ = new MusicButton([this] { return sources_ ? &sources_->players : nullptr; });
  prepare(music_button_);
  music_button_->on([this] { open_music(); });
  music_button_->hide();
  dots_ = new WorkspaceDots([this](std::size_t number) { tasks_.go_to_workspace(number); });
  dots_->hide();
  clock_ = new ClockButton(0, 0, 10, 10);
  prepare(clock_);
  clock_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size);
  clock_->on([this] { open_calendar(); });
  desktop_ = new N_Button(0, 0, 10, 10);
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
          .add_power = [this](Menu &menu) { Power::add_to(menu, power_.all()); },
          .add_user = [this](Menu &menu) {
            if (apps_.get(kSettingsProgram)) menu.add(_("Account settings…"), [this] { open_settings_program("accounts"); }, first_icon({"preferences-system-symbolic"}, kMenuIcon));
            Power::add_to(menu, power_.session());
          },
          .picture = [this](int width, int height) {
            const Rect r = screen_rect();
            const double scale = Ntk::screen_scale(screen_num());
            const auto pixels = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
            return tasks_.screen_picture({pixels(r.x), pixels(r.y), pixels(r.w), pixels(r.h)}, width, height);
          },
          .shown = [this] {
            tasks_.fullscreen(static_cast<xcb_window_t>(n_xid(start_screen_.get())));
          },
          .reload = [this] { load_apps(); update(); },
          .desks = [this] { return desks(); },
          .go_to_desk = [this](std::size_t number) { tasks_.go_to_workspace(number); },
          .live = [this](const App &app) { return live(app); },
          .open_weather = [this] {
            if (weather_.place()) open_weather();
            else open_settings_program("weather");
          },
          .wants = [this](const char *setting) { return !sources_ || !sources_->settings.available() || sources_->settings.on(setting); },
          .motion = [this] { return sources_ && sources_->settings.available() ? sources_->settings.text(kStartMotion) : std::string(); }});
  sources_ = std::make_unique<Sources>([this] { sources_changed(); }, [this](const std::string &device, Bluetooth::Loss why) {
    if (bluetooth_watch_) bluetooth_watch_->lost(device, why);
  });
  bluetooth_watch_ = std::make_unique<BluetoothWatch>(sources_->bluetooth);
  cue_player_ = std::make_unique<CuePlayer>(sources_->sound, sources_->settings);
  N_Group::current(nullptr);
  osd_ = std::make_unique<Osd>();
  changes_ = std::make_unique<Changes>(*sources_, *osd_);
  media_keys_ = std::make_unique<MediaKeys>(*sources_, *osd_, [this] { changes_->level_was_shown(); });
  missed_ = std::make_unique<MissedNotifications>([this] { missed_changed(); });
  take_place();
  on_tick(this);
  update();
  the_bar = this;
  Ntk::add_handler(on_event);
}

Bar::~Bar() {
  the_bar = nullptr;
  Ntk::remove_handler(on_event);
  // Hiding tells the buttons, which ask the sources: not after those are gone.
  start_screen_.reset();
  hide();
  Ntk::remove_timeout(on_tick, this);
  Ntk::remove_timeout(on_slide, this);
  Ntk::remove_timeout(on_watch, this);
  Ntk::remove_timeout(on_settled, this);
  Ntk::remove_timeout(on_hover, this);
  Ntk::remove_timeout(on_preview, this);
  Ntk::remove_timeout(on_over_start, this);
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
    the_bar->take_place();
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

void Bar::look_at_desks() {
  if (start_screen_) start_screen_->look_at_desks();
  const bool wanted = !sources_ || !sources_->settings.available() || sources_->settings.on(kTaskbarWorkspaces);
  dots_->set(wanted ? desks() : std::vector<Desk>());
  if (dots_->useful() == (dots_->visible() != 0)) return;
  if (dots_->useful()) dots_->show();
  else dots_->hide();
  arrange();
  redraw();
}

void Bar::update() {
  if (start_screen_) start_screen_->active_window(tasks_.active());
  look_at_desks();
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
      button->hovered = [this, button](bool on) { hovered(*button, on); };
      button->dragged = [this, button] {
        hide_previews();
        drag(*button);
      };
      button->dropped = [this] { save_settings(); };
    }
    button->set(entry.app, std::move(entry.tasks), tasks_.active(), tasks_,
                place_.small ? kSmallIcon : kIcon, place_.edge);
    button->pinned = settings_.contains(entry.key);
    buttons_.push_back(button);
  }
  for (TaskButton *button : old) {
    button->hide();
    Ntk::delete_widget(button);  // later: it may be the one that was pressed
  }
  arrange();
  redraw();
  windows_moved();
  refresh_previews();
}

void Bar::arrange() {
  if (!desktop_) return;  // still being made
  const bool standing = place_.vertical();
  const int full = place_.thickness(), across = place_.shift() + kPad, thick = full - 2 * kPad;
  constexpr int kRoundEnd = 6;  // more room beside round corners
  const int edge = place_.floating ? kRoundEnd : 0;
  const auto put = [&](N_Widget *w, int along, int length) {
    if (standing) w->resize(across, along, thick, length);
    else w->resize(along, across, length, thick);
  };
  put(start_, kPad + edge, full);

  // From the end of the bar on.
  int end = (standing ? h() : w()) - kDesktopWidth - 2 - edge;
  put(desktop_, end, kDesktopWidth);
  clock_->labelsize(N_Relief::type(RELIEF_TYPE_LABEL).size - (standing ? place_.small ? 3 : 2 : 0));
  n_font(clock_->labelfont(), clock_->labelsize());
  int width = 0, height = 0;
  // As wide as with zeros, or everything beside it would move with each second.
  std::string widest = clock_->label() ? clock_->label() : "";
  std::ranges::replace_if(widest, [](char c) { return c >= '0' && c <= '9'; }, '0');
  n_measure(widest.c_str(), width, height, 0);
  clock_->standing(standing);
  const int clock = standing ? height + kClockPad + clock_->room_for_light() : width + 2 * kClockPad;
  end -= clock + kBetween;
  put(clock_, end, clock);
  for (SignsButton *signs : {static_cast<SignsButton *>(status_), static_cast<SignsButton *>(weather_button_)}) {
    if (!signs->visible()) continue;
    signs->vertical(standing);
    const int length = signs->wanted_length();
    end -= length + kBetween;
    put(signs, end, length);
  }
  if (music_button_->visible()) {
    music_button_->vertical(standing);
    const int length = music_button_->wanted_length();
    end -= length + kBetween;
    put(music_button_, end, length);
  }
  end -= tray_->wanted_length() + kBetween;
  tray_->arrange(end, across, thick, standing);
  if (dots_->visible()) {  // not among the programs, which stay where the hand knows them
    dots_->vertical(standing);
    const int length = dots_->wanted_length();
    end -= length + kBetween;
    put(dots_, end, length);
  }

  int at = kPad + edge + full + kBetween;
  const auto count = static_cast<int>(buttons_.size());
  if (count == 0) return;
  const int button = std::clamp((end - at) / count - kBetween, kMinButton, full);
  for (TaskButton *b : buttons_) {
    // Those that don't fit even when narrow; a real screen has room for over 40.
    if (at + button > end) b->hide();
    else b->show();
    put(b, at, button);
    at += button + kBetween;
  }
}

void Bar::resize(int x, int y, int w, int h) {
  N_Shell_Window::resize(x, y, w, h);
  arrange();
  take_shape();
}

void Bar::draw() {
  N_Shell_Window::draw();
  if (place_.floating) return;  // its shadow sets it apart
  n_color(N_Relief::color(RELIEF_LINE));
  switch (place_.edge) {  // the side of the windows
    case Side::Bottom: n_xyline(0, 0, w() - 1); break;
    case Side::Top: n_xyline(0, h() - 1, w() - 1); break;
    case Side::Left: n_yxline(w() - 1, 0, h() - 1); break;
    case Side::Right: n_yxline(0, 0, h() - 1); break;
  }
}

int Bar::handle(int event) {
  if ((event == NTK_ENTER || event == NTK_MOVE) && goal_ > 0) come();
  if (N_Shell_Window::handle(event)) return 1;
  // Beside the buttons.
  if (event == NTK_PUSH) return 1;
  if (event == NTK_RELEASE && Ntk::event_button() == NTK_RIGHT_MOUSE) {
    open_settings();
    return 1;
  }
  return 0;
}

void Bar::follow_settings() {
  const SettingsClient &settings = sources_->settings;
  if (!settings.available()) return;  // then it stays as it is
  set_place({.edge = side_by_name(settings.text(kTaskbarEdge)),
             .small = settings.on(kTaskbarSmall),
             .floating = settings.on(kTaskbarFloats)});
  set_hiding(hiding_by_name(settings.text(kTaskbarHiding)));
  if (std::exchange(seconds_, settings.on(kTaskbarSeconds)) != seconds_) {
    Ntk::remove_timeout(on_tick, this);
    on_tick(this);
  }
  weather_.place(settings.text(kWeatherPlace));
  look_at_desks();
}

void Bar::set_place(BarPlace place) {
  place.out = place_.out;
  if (place == place_) return take_shape();  // the corners may be new
  place.out = place_.out == 0 ? 0 : place.hidden();
  goal_ = place.out;
  place_ = place;
  take_place();
  update_later_ = true;  // the icons may have another size
  time_.clear();
  tick();
  if (!menu_open_ && std::exchange(update_later_, false)) update();
  arrange();
  redraw();
}

void Bar::drag(TaskButton &button) {
  // Among the pinned ones, which come first.
  const auto pinned = static_cast<int>(std::ranges::count_if(buttons_, &TaskButton::pinned));
  if (pinned < 2) return;
  const TaskButton &first = *buttons_.front();
  const int way = place_.vertical() ? Ntk::event_y() - first.y() : Ntk::event_x() - first.x();
  const int step = (place_.vertical() ? button.h() : button.w()) + kBetween;
  const int to = std::clamp(way / step, 0, pinned - 1);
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
  if (mouse == NTK_MIDDLE_MOUSE) hide_previews();
  if (button.windows.empty() || mouse == NTK_MIDDLE_MOUSE) {
    if (app) start(*app, app->command);
    return;
  }
  if (button.windows.size() > 1) {
    if (!show_previews(button)) open_windows(button);
    return;
  }
  hide_previews();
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
  menu.add(settings_.contains(app.id) ? _("Remove from the taskbar") : _("Keep on the taskbar"), "view-pin-symbolic",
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
    menu.add(windows.size() == 1 ? _("Close the window") : _("Close all windows"), "window-close-symbolic",
             [this, windows] {
               for (const xcb_window_t w : windows) tasks_.close(w);
             });
  }
  show_menu(menu, button);
}

std::optional<LiveText> Bar::live(const App &app) const {
  constexpr int kLiveIcon = 28;
  if (app.id == StartSettings::kWeather) {
    const Forecast *forecast = weather_.forecast();
    if (!weather_.place()) return LiveText{.title = _("No place yet"), .text = _("Press here to choose one.")};
    if (!forecast) return std::nullopt;
    const bool fahrenheit = sources_ && sources_->settings.on(kWeatherFahrenheit);
    LiveText out{.title = temperature_text(forecast->now.temperature, fahrenheit), .text = weather_text(forecast->now.code), .large = true};
    if (weather_.place()) out.text += "\n" + printable(weather_.place()->name);
    for (const char *name : weather_icons(forecast->now.code, forecast->now.day))
      if (!out.icon) out.icon = find_icon(name, kLiveIcon);
    return out;
  }
  const auto is_of = [&app](const std::string &entry) { return !entry.empty() && app.id == entry + ".desktop"; };
  if (const Player *player = sources_ ? sources_->players.current() : nullptr; player && !player->stopped && is_of(player->entry))
    return LiveText{.title = player->title.empty() ? player->name : player->title, .text = player->artist + "\n" + player->album};
  LiveText news;
  for (const Missed &m : missed_ ? missed_->all() : std::vector<Missed>()) {
    if (!is_of(m.entry)) continue;
    if (news.count++ == 0) {
      news.title = printable(m.title);
      news.text = printable(m.text);
    }
  }
  if (news.count > 0) return news;
  if (std::ranges::find(app.categories, "Calendar") == app.categories.end()) return std::nullopt;
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (!localtime_r(&now, &local)) return std::nullopt;
  // TRANSLATORS: a day for strftime(3) below its number: "Sunday, December"
  return LiveText{.title = std::to_string(local.tm_mday), .text = format_time(_("%A, %B"), local), .large = true};
}

std::vector<Desk> Bar::desks() {
  constexpr int kSmall = 16;
  std::vector<Desk> out;
  for (const Tasks::Workspace &workspace : tasks_.workspaces()) {
    Desk desk{.name = printable(workspace.name), .current = workspace.current, .windows = {}};
    for (const auto &w : workspace.windows) {
      const App *app = apps_.of_window(w.task->names);
      N_Image *icon = app ? find_icon(app->icon, kSmall) : nullptr;
      desk.windows.push_back({w.x, w.y, w.w, w.h, icon ? icon : generic_icon(kSmall)});
    }
    out.push_back(std::move(desk));
  }
  return out;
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
  menu.add(_("Show the desktop"), "user-desktop-symbolic", [this] { tasks_.toggle_desktop(); });
  menu.divider();
  Power::add_to(menu, power_.all());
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
                                    .add_power = [this](Menu &menu) { Power::add_to(menu, power_.all()); }});
    quick_->closed.connect([this] { pass_click(status_); });
  }
  if (!quick_->shown() && Ntk::grab()) return;  // a menu is open
  come();
  quick_->toggle(*status_, place_.rest(screen_rect(), work_area()), place_.edge);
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
  if (bluetooth_watch_) bluetooth_watch_->look();
  if (changes_) changes_->look(quick_ && quick_->shown());
  follow_settings();
  status_->refresh();
  music_changed();
  weather_changed();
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
  if (Rect{anchor->x(), anchor->y(), anchor->w(), anchor->h()}.contains(x, y)) return;
  Ntk::e_x = x;
  Ntk::e_y = y;
  Ntk::handle(NTK_PUSH, this);
}

void Bar::light_clock(bool on) {
  if (!clock_->light(on)) return;
  arrange();  // the light needs room
  redraw();
}

void Bar::open_calendar() {
  if (!calendar_) {
    calendar_ = std::make_unique<ClockPanel>([this] { missed_->clear(); });
    calendar_->closed.connect([this] { pass_click(clock_); });
  }
  if (calendar_->shown()) return calendar_->close();
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (localtime_r(&now, &local)) calendar_->show_month(local.tm_year + 1900, local.tm_mon + 1);
  load_apps();
  fill_calendar();
  missed_->look_at_all();
  light_clock(false);
  open_beside(*calendar_, *clock_);
}

void Bar::fill_calendar() {
  std::vector<ListRow> rows;
  for (const Missed &m : missed_->all()) {
    const App *app = apps_.get(m.entry + ".desktop");
    const std::string id = app ? app->id : "", name = !m.app.empty() ? m.app : app ? app->name : "";
    ListRow row = missed_row(m, name, app ? app->icon : "");
    row.press = [this, number = m.id, id] {
      calendar_->close();
      // Its program may have been closed since.
      missed_->open(number, static_cast<std::uint32_t>(n_event_time), [this, id] {
        if (!id.empty()) start_id(id);
      });
    };
    row.forget = [this, number = m.id] { missed_->forget(number); };
    rows.push_back(std::move(row));
  }
  calendar_->fill(rows, most_beside());
}

void Bar::missed_changed() {
  if (!missed_) return;  // it is still being made
  if (calendar_ && calendar_->shown()) {
    missed_->look_at_all();
    fill_calendar();
    put_beside(*calendar_, *clock_);
  }
  light_clock(missed_->has_new());
  if (start_screen_) start_screen_->look_at_live();
}

// NTK opens popovers below or above a widget; beside a bar that stands is ours.
void Bar::open_beside(N_Popover &window, N_Widget &part) {
  come();
  window.popup(&part);
  put_beside(window, part);
}

void Bar::put_beside(N_Popover &window, const N_Widget &part) {
  const Rect at{part.x() + x_root(), part.y() + y_root(), part.w(), part.h()};
  const Rect r = place_.beside(at, window.w(), window.h(), screen_rect(), work_area());
  window.position(r.x, r.y);
}

int Bar::most_beside() const {
  constexpr int kAround = 2 * 8;  // as BarPlace::beside() leaves it
  return place_.rest(screen_rect(), work_area()).h - kAround;
}

void Bar::open_weather() {
  if (!weather_view_) {
    std::function<void()> settings;
    if (apps_.get(kSettingsProgram)) settings = [this] { open_settings_program("weather"); };
    N_Group::current(nullptr);
    weather_view_ = std::make_unique<WeatherView>(weather_, std::move(settings));
    weather_view_->closed.connect([this] { pass_click(weather_button_); });
  }
  if (weather_view_->shown()) return weather_view_->close();
  weather_view_->refresh(sources_->settings.on(kWeatherFahrenheit), most_beside());
  open_beside(*weather_view_, *weather_button_);
}

void Bar::open_music() {
  if (!music_view_) {
    N_Group::current(nullptr);
    music_view_ = std::make_unique<MusicView>(sources_->players);
    music_view_->closed.connect([this] { pass_click(music_button_); });
  }
  if (music_view_->shown()) return music_view_->close();
  music_view_->refresh();
  open_beside(*music_view_, *music_button_);
}

void Bar::music_changed() {
  const SettingsClient &settings = sources_->settings;
  const bool wanted = !settings.available() || settings.on(kTaskbarMusic);
  if (music_button_->refresh() && wanted) music_button_->show();
  else music_button_->hide();
  if (!music_view_ || !music_view_->shown()) return;
  if (music_button_->visible()) music_view_->refresh();
  else music_view_->close();
}

void Bar::weather_changed() {
  if (!sources_) return;
  const bool fahrenheit = sources_->settings.on(kWeatherFahrenheit);
  if (weather_button_->refresh(weather_, fahrenheit)) weather_button_->show();
  else weather_button_->hide();
  if (weather_view_ && weather_view_->shown()) {
    if (weather_.place()) weather_view_->refresh(fahrenheit, most_beside());
    else weather_view_->close();
  }
  if (start_screen_) start_screen_->look_at_live();
  arrange();
  redraw();
}

void Bar::open_settings() {
  Menu menu;
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_work_area(x, y, width, height, screen_num());
  const double scale = Ntk::screen_scale(screen_num());
  const auto pixels = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
  const Tasks::Area area{pixels(x), pixels(y), pixels(width), pixels(height)};
  menu.add(_("Cascade windows"), "view-dual-symbolic",
           [&] { tasks_.arrange(Tasks::Arrangement::Cascade, area); });
  menu.add(_("Stack windows"), "view-list-symbolic", [&] { tasks_.arrange(Tasks::Arrangement::Stacked, area); });
  menu.add(_("Windows side by side"), "view-grid-symbolic",
           [&] { tasks_.arrange(Tasks::Arrangement::SideBySide, area); });
  menu.add(_("Show the desktop"), "user-desktop-symbolic", [this] { tasks_.toggle_desktop(); });
  menu.divider();
  if (const App *monitor = apps_.with_category("Monitor")) {
    N_Image *const icon = find_icon(monitor->icon, kMenuIcon);
    menu.add(monitor->name, [this, id = monitor->id] { start_id(id); },
             icon ? icon : first_icon({"utilities-system-monitor-symbolic"}, kMenuIcon));
    menu.divider();
  }
  if (sources_->settings.available()) add_place_settings(menu);
  if (apps_.get(kSettingsProgram)) {
    menu.divider();
    menu.add(_("Taskbar settings…"), "preferences-system-symbolic", [this] { open_settings_program("taskbar"); });
  }
  show_menu_at(menu, place_.vertical() ? Ntk::event_y() : Ntk::event_x());  // where the pointer is
}

void Bar::add_place_settings(Menu &menu) {
  const auto choices = [&](const std::string &name, const char *symbol, const char *setting, const std::string &now,
                           std::initializer_list<std::pair<const char *, const char *>> list) {
    menu.begin(name, first_icon({symbol}, kMenuIcon));
    for (const auto &[value, text] : list)
      menu.add_check(text, now == value, [this, setting, value = std::string(value)] {
        sources_->settings.set(setting, value);
      });
    menu.end();
  };
  const SettingsClient &settings = sources_->settings;
  choices(_("Place on the screen"), "video-display-symbolic", kTaskbarEdge, settings.text(kTaskbarEdge),
          {{"bottom", _("Bottom")}, {"top", _("Top")}, {"left", _("Left")}, {"right", _("Right")}});
  choices(_("Hiding"), "go-down-symbolic", kTaskbarHiding, settings.text(kTaskbarHiding),
          {{"never", _("Always shown")}, {"smart", _("Hide when a window needs the room")},
           {"always", _("Hide when not in use")}});
  menu.add_check(_("Small taskbar"), place_.small,
                 [this] { sources_->settings.set(kTaskbarSmall, !place_.small); });
  menu.add_check(_("Floating taskbar"), place_.floating,
                 [this] { sources_->settings.set(kTaskbarFloats, !place_.floating); });
  menu.add_check(_("Seconds on the clock"), seconds_, [this] { sources_->settings.set(kTaskbarSeconds, !seconds_); });
}

void Bar::show_menu(Menu &menu, const N_Widget &at) { show_menu_at(menu, place_.vertical() ? at.y() : at.x()); }

void Bar::show_menu_at(Menu &menu, int along) {
  hide_previews();
  menu_open_ = true;
  if (place_.vertical()) menu.show_at(place_.edge == Side::Left ? w() : 0, along, 1, 1);
  else menu.show(along, h());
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
  constexpr auto kMinute = std::chrono::duration<double>(std::chrono::minutes(1)).count();
  const double now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
  const double step = self->seconds_ ? 1 : kMinute, left = step - std::fmod(now, step);
  Ntk::add_timeout(std::min(left, kMaxTick), on_tick, data);
}

void Bar::tick() {
  constexpr std::time_t kInMinute = 60;
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  tzset();  // the user may have travelled
  if (!localtime_r(&now, &local)) return;
  weather_.look(now);
  std::string text;
  if (place_.vertical()) {
    // TRANSLATORS: a short date for strftime(3) that fits into 40 pixels, such as "Dec 27"
    // xgettext:no-c-format
    const char *date = _("%b %e");
    text = format_time(twelve_hours() ? (seconds_ ? "%I:%M\n:%S %p" : "%I:%M\n%p") : seconds_ ? "%H:%M\n:%S" : "%H:%M", local) + "\n" +
           format_time(date, local);
  } else {
    text = format_time(twelve_hours() ? (seconds_ ? "%I:%M:%S %p" : "%I:%M %p") : seconds_ ? "%H:%M:%S" : "%H:%M", local) +
           (place_.small ? "" : "\n" + format_time("%x", local));
  }
  if (text == time_) return;
  const bool only_seconds = now / kInMinute == ticked_ / kInMinute && text.size() == time_.size();
  ticked_ = now;
  time_ = text;
  if (only_seconds) {
    clock_->copy_label(text.c_str());
    damage(NTK_DAMAGE_ALL, clock_->x(), clock_->y(), clock_->w(), clock_->h());  // the bar is behind it
    return;
  }
  if (quick_) quick_->refresh();
  if (start_screen_) {
    start_screen_->tick();
    start_screen_->look_at_live();
  }
  clock_->copy_label(text.c_str());
  // TRANSLATORS: a date for strftime(3), such as "Sunday, December 27, 2026"
  clock_->copy_tooltip(format_time(_("%A, %B %e, %Y"), local).c_str());
  arrange();
  redraw();
}

}  // namespace nde
