// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "start_screen.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Input.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scrollbar.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <memory>
#include <utility>

#include "bookmarks.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "menus.hpp"
#include "portrait.hpp"
#include "quit_signals.hpp"
#include "settings_client.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "times.hpp"

namespace nde {

namespace {

constexpr int kMargin = kStartMargin;
constexpr int kHead = 128;           // the title's part at the top
constexpr int kFoot = 80;
constexpr int kUnit = kTileUnit, kGap = kTileGap;
constexpr int kGroupGap = 32;
constexpr int kRow = 48, kListWidth = 264, kHeading = 40;
constexpr int kListIcon = 28;
constexpr int kSearchWidth = 280;
constexpr int kKey = 44;
// It appears from a little below. Short: whoever opens it wants something else.
constexpr double kAppear = 0.18, kFrame = 1.0 / 120;  // seconds
constexpr int kRise = 40;
constexpr double kSlide = 0.32;  // for a whole screen
constexpr double kScrollPart = 0.22;  // of the way that is left, in each frame
constexpr double kScrollFrame = 1.0 / 60;

// Quiet things don't paint what is behind them; with a pattern there, they have to.
class QuietButton : public N_Button {
 public:
  QuietButton(const Backdrop &behind, int w, int h) : N_Button(0, 0, w, h), behind_(behind) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
    labelcolor(N_Relief::color(RELIEF_TEXT));
    visible_focus(0);
  }

 protected:
  void draw() override {
    behind_.draw(x(), y(), w(), h());
    N_Button::draw();
  }

 private:
  const Backdrop &behind_;
};

class SearchField : public N_Search_Input {
 public:
  explicit SearchField(const Backdrop &behind) : N_Search_Input(0, 0, kSearchWidth, kKey), behind_(behind) {}

 protected:
  void draw() override {
    if (damage() & NTK_DAMAGE_ALL) behind_.draw(x(), y(), w(), h());  // its corners show it
    N_Search_Input::draw();
  }

 private:
  const Backdrop &behind_;
};

class ScrollLine : public N_Scrollbar {
 public:
  explicit ScrollLine(const Backdrop &behind) : N_Scrollbar(0, 0, 10, 12), behind_(behind) {
    type(NTK_HORIZONTAL);
  }

 protected:
  void draw() override {
    behind_.draw(x(), y(), w(), h());
    // Where N_Scrollbar has them: a square at each end, the thumb in between.
    const int track = w() - 2 * h();
    if (track <= 0 || maximum() <= minimum()) return;
    const int thumb = std::max(static_cast<int>(slider_size() * track), 2 * h());
    const double at = std::clamp((value() - minimum()) / (maximum() - minimum()), 0.0, 1.0);
    const bool used = Ntk::belowmouse() == this || Ntk::pushed() == this;
    n_color(N_Relief::color(used ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    n_rounded_rectf(x() + h() + static_cast<int>(at * (track - thumb)), y() + 3, thumb, h() - 6, 3);
  }

 private:
  const Backdrop &behind_;
};

}  // namespace

// The user, with their picture and name.
class UserKey : public QuietButton {
 public:
  explicit UserKey(const Backdrop &behind) : QuietButton(behind, 10, kKey) {
    align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    look();
  }

  // Both may be other ones than the last time.
  void look() {
    const Self self = myself();
    name_ = printable(self.shown);
    portrait_ = std::make_unique<Portrait>(self.shown, picture_of(self.home, self.name));
  }

  int wanted_width() const {
    n_font(labelfont(), labelsize());
    return std::min(kEdge + kSide + kBeside + static_cast<int>(n_width(name_.c_str())) + 2 * kEdge, kWidest);
  }

 protected:
  void draw() override {
    QuietButton::draw();
    const int top = y() + (h() - kSide) / 2 + (value() ? 2 : 0), left = x() + kEdge + kSide + kBeside;
    portrait_->draw(x() + kEdge, top, kSide);
    n_font(labelfont(), labelsize());
    n_color(labelcolor());
    const int room = x() + w() - kEdge - left;
    n_draw(shortened(name_, room).c_str(), left, top, room, kSide, NTK_ALIGN_LEFT, nullptr, 0);
  }

 private:
  static constexpr int kSide = 32, kEdge = 6, kBeside = 10, kWidest = 320;
  std::string name_;
  std::unique_ptr<Portrait> portrait_;
};

// The time beside the user, with the date below it.
class TimeText : public N_Widget {
 public:
  explicit TimeText(const Backdrop &behind) : N_Widget(0, 0, 10, kKey), behind_(behind) { look(); }

  bool look() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    if (!localtime_r(&now, &local)) return false;
    // TRANSLATORS: a short date for strftime(3), such as "Sun, Dec 27"
    // xgettext:no-c-format
    const char *format = _("%a, %b %e");
    std::string date = format_time(format, local), time = format_time(twelve_hours() ? "%I:%M %p" : "%H:%M", local);
    if (date == date_ && time == time_) return false;
    date_ = std::move(date);
    time_ = std::move(time);
    copy_label((time_ + ", " + date_).c_str());  // what screen readers say
    return true;
  }

  int wanted_width() const {
    n_font(NTK_HELVETICA_BOLD, kLarge);
    const double time = n_width(time_.c_str());
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    return static_cast<int>(std::ceil(std::max(time, n_width(date_.c_str())))) + 2 * kGap;
  }

 protected:
  void draw() override {
    behind_.draw(x(), y(), w(), h());
    constexpr int kTime = 26;
    n_color(N_Relief::color(RELIEF_TEXT));
    n_font(NTK_HELVETICA_BOLD, kLarge);
    n_draw(time_.c_str(), x(), y(), w() - kGap, kTime, NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE, nullptr, 0);
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    n_draw(date_.c_str(), x(), y() + kTime, w() - kGap, h() - kTime, NTK_ALIGN_RIGHT | NTK_ALIGN_INSIDE, nullptr, 0);
  }

 private:
  static constexpr int kLarge = 20;
  const Backdrop &behind_;
  std::string time_, date_;
};

// What lies on it is only seen in its place, also while the board is on its way there.
void StartScreen::Board::place(int w, int h) { resize(0, kHead, w, h); }

void StartScreen::Board::draw() {
  n_push_clip(0, kHead, w(), h());
  draw_children();
  n_pop_clip();
}

StartScreen::StartScreen(const Apps &apps, std::filesystem::path file, Host host)
    : N_Shell_Window(800, 600), apps_(apps), settings_(std::move(file)), host_(std::move(host)), finder_([this] { found_more(); }) {
  copy_label(_("Start"));
  layer(OVERLAY);
  edges(EDGE_ALL);
  reserve(-1);
  keyboard(KEYBOARD_ALWAYS);
  screen(0);
  color(N_Relief::color(RELIEF_GROUND));
  callback([](N_Widget *w, void *) { static_cast<StartScreen *>(w)->leave(); });  // Escape

  title_ = new N_Box(0, 0, 10, 10);
  title_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title_->labelsize(40);
  title_->labelcolor(N_Relief::color(RELIEF_TEXT));

  search_ = new SearchField(backdrop_);
  search_->placeholder(_("Search"));
  search_->when(NTK_WHEN_CHANGED | NTK_WHEN_ENTER_KEY_ALWAYS);
  search_->on([this] {
    if (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter) {
      if (view_ == View::Found && !tiles_.empty()) press(std::string(tiles_[0]->id), *tiles_[0]);
      return;
    }
    editing_ = false;
    look_for_more();
    show_view(search_->size() > 0 ? View::Found : View::Tiles);
  });
  time_ = new TimeText(backdrop_);
  user_ = new UserKey(backdrop_);
  power_ = new QuietButton(backdrop_, kKey, kKey);
  power_->copy_tooltip(_("Power"));
  if (N_Image *icon = find_icon("system-shutdown-symbolic", 20)) power_->image(icon);
  else power_->copy_label("⏻");
  style_ = new QuietButton(backdrop_, kKey, kKey);
  style_->copy_tooltip(_("Pattern and colour"));
  if (N_Image *icon = find_icon("preferences-color-symbolic", 20)) style_->image(icon);
  else style_->copy_label("◑");
  style_->on([this] { open_style(); });
  more_ = new QuietButton(backdrop_, 10, kKey);
  user_->on([this] {
    Menu menu;
    host_.add_user(menu);
    open_menu(menu, *user_);
  });
  power_->on([this] { open_power(); });
  more_->on([this] {
    if (editing_) return edit(false);
    search_->value("");
    show_view(view_ == View::Tiles ? View::All : View::Tiles);
  });

  board_ = new Board;
  desks_ = new DeskStrip(backdrop_, [this](std::size_t number) {
    close();
    host_.go_to_desk(number);
  });
  bar_ = new ScrollLine(backdrop_);
  bar_->on([this] { scroll_to(static_cast<int>(bar_->value())); });
  end();
  resizable(nullptr);
  desktop_.id = StartSettings::kDesktop;
  desktop_.name = _("Desktop");
  desktop_.icon = "user-desktop";
  weather_.id = StartSettings::kWeather;
  weather_.name = _("Weather");
  weather_.icon = "weather-few-clouds";
  if (!settings_.load()) choose_first_tiles();
  if (settings_.offer_desktop()) settings_.save();  // when it can't be written, it is there all the same
  color(ground_colour(settings_.background));
}

StartScreen::~StartScreen() {
  Ntk::remove_timeout(on_appear, this);
  Ntk::remove_timeout(on_scroll, this);
  end_slide();
  let_go();
}

// On the first start: the user's own programs for what people do.
void StartScreen::choose_first_tiles() {
  const auto add = [this](const std::string &id, TileSize size) {
    if (!id.empty() && !settings_.contains(id)) settings_.tiles.push_back({id, size});
  };
  add(default_app("x-scheme-handler/https", apps_), TileSize::Wide);
  add(default_app("inode/directory", apps_), TileSize::Medium);
  for (const char *type : {"x-scheme-handler/mailto", "text/plain", "image/png", "video/mp4",
                           "audio/mpeg", "application/pdf"})
    add(default_app(type, apps_), TileSize::Medium);
  for (const char *category : {"TerminalEmulator", "Calculator", "Calendar", "Monitor",
                               "WordProcessor", "Spreadsheet", "InstantMessaging", "PackageManager"})
    if (const App *app = apps_.with_category(category)) add(app->id, TileSize::Medium);
  settings_.save();  // when it can't be written, they are found again next time
}

void StartScreen::open() {
  if (shown() || asked_to_quit()) return;
  search_->value("");
  user_->look();
  time_->look();
  desks_->set(host_.wants(kStartWorkspaces) ? host_.desks() : std::vector<Desk>());
  view_ = View::Tiles;
  editing_ = false;
  offset_ = 0;
  was_active_ = false;
  screen_ = {};
  if (settings_.contains(StartSettings::kDesktop)) {
    // Twice: a large tile is square, and the screen is not.
    const int most = static_cast<int>(2 * kGroupColumns * kUnit * Ntk::screen_scale(screen_num()));
    screen_ = host_.picture(most, most);
  }
  fill();
  const bool still = N_Relief::reduced_motion() || !composited();
  opacity(still ? 1 : 0);
  show();
  if (!still) {
    place_y_ = y();
    rise_ = kRise;
    for (int i = 0; i < Ntk::screen_count(); ++i) {  // on a monitor below it would be seen there
      int other_x = 0, other_y = 0, other_w = 0, other_h = 0;
      Ntk::screen_xywh(other_x, other_y, other_w, other_h, i);
      if (other_y >= y() + h()) rise_ = 0;
    }
    opened_ = std::chrono::steady_clock::now();
    Ntk::add_timeout(kFrame, on_appear, this);
  }
  search_->take_focus();
  host_.shown();
}

void StartScreen::close() {
  if (picker_) picker_->close();
  if (!shown()) return;
  Ntk::remove_timeout(on_appear, this);
  Ntk::remove_timeout(on_scroll, this);
  end_slide();
  let_go();
  hide();
}

void StartScreen::on_appear(void *self) { static_cast<StartScreen *>(self)->appear(); }

void StartScreen::appear() {
  const std::chrono::duration<double> since = std::chrono::steady_clock::now() - opened_;
  const double left = 1 - std::min(since.count() / kAppear, 1.0), rest = left * left * left;  // fast, then slower
  opacity(1 - rest);
  position(x(), place_y_ + static_cast<int>(rest * rise_));
  if (left > 0) Ntk::repeat_timeout(kFrame, on_appear, this);
}

void StartScreen::toggle() {
  if (shown()) close();
  else open();
}

void StartScreen::refresh() {
  if (shown()) fill();
}

void StartScreen::active_window(unsigned long window) {
  // Not when it is the one that was in use before: it still is until we are.
  const bool other = window != 0 && (was_active_ || window != active_before_);
  if (!shown()) {
    active_before_ = window;
  } else if (window == n_xid(this)) {
    was_active_ = true;
  } else if (other && !menu_open_) {
    active_before_ = window;
    close();
  }
}

void StartScreen::resize(int x, int y, int w, int h) {
  const bool changed = w != this->w() || h != this->h();
  N_Shell_Window::resize(x, y, w, h);
  if (changed && bar_) fill();
}

void StartScreen::arrange() {
  const int right = w() - kMargin;
  power_->resize(right - kKey, 40, kKey, kKey);
  style_->resize(power_->x() - kKey, 40, kKey, kKey);
  search_->resize(style_->x() - kGap - kSearchWidth, 40, kSearchWidth, kKey);
  const int width = user_->wanted_width();
  user_->resize(search_->x() - kGap - width, 40, width, kKey);
  const int clock = time_->wanted_width();
  time_->resize(user_->x() - kGap - clock, 40, clock, kKey);
  title_->resize(kMargin, 32, std::max(time_->x() - kMargin - kGap, 10), 60);
  more_->copy_label(editing_ ? _("Done") : view_ == View::Tiles ? _("All programs  ↓") : _("Tiles  ↑"));
  n_font(more_->labelfont(), more_->labelsize());
  int more = 0, height = 0;
  n_measure(more_->label(), more, height, 0);
  more_->resize(kMargin - 12, h() - kFoot + 20, more + 32, kKey);
  board_->place(w(), h() - kHead - kFoot);
  const int desks = desks_->wanted_width(right - more_->x() - more_->w() - 2 * kMargin);
  desks_->place(right - desks, h() - kFoot + (kFoot - DeskStrip::kHigh) / 2, desks);
  const int end = desks > 0 ? right - desks - kMargin : right;
  bar_->resize(more_->x() + more_->w() + kMargin, h() - kFoot + 36, std::max(end - more_->x() - more_->w() - kMargin, 10), 12);
}

void StartScreen::show_view(View view) {
  const View before = std::exchange(view_, view);
  if (view == before) return fill();
  offset_ = 0;
  // Whoever types wants to see at once what is found.
  const bool slides = shown() && before != View::Found && view != View::Found && !N_Relief::reduced_motion() && host_.motion() != "nowhere";
  if (!slides) return fill();
  end_slide();
  Board *const old = board_;
  N_Group *group = N_Group::current();
  N_Group::current(nullptr);
  board_ = new Board;
  insert(*board_, old);
  N_Group::current(group);
  fill();
  leaving_ = old;  // filling ends a slide
  start_slide(view == View::Tiles);
}

void StartScreen::start_slide(bool back) {
  back_ = back;
  sideways_ = host_.motion() == "side";
  slid_ = std::chrono::steady_clock::now();
  slide();
}

void StartScreen::on_slide(void *self) { static_cast<StartScreen *>(self)->slide(); }

void StartScreen::slide() {
  if (!leaving_) return;
  const std::chrono::duration<double> since = std::chrono::steady_clock::now() - slid_;
  const double left = 1 - std::min(since.count() / kSlide, 1.0);
  if (left <= 0) return end_slide();
  const int all = sideways_ ? w() : board_->h();
  const int rest = static_cast<int>(std::lround(left * left * left * all)), way = back_ ? -1 : 1;
  const auto put = [this](Board &board, int by) { board.position(sideways_ ? by : 0, kHead + (sideways_ ? 0 : by)); };
  put(*board_, way * rest);
  put(*leaving_, way * (rest - all));
  redraw();
  Ntk::add_timeout(kFrame, on_slide, this);
}

void StartScreen::end_slide() {
  Ntk::remove_timeout(on_slide, this);
  if (!leaving_) return;
  N_Group::remove(leaving_);
  Ntk::delete_widget(std::exchange(leaving_, nullptr));  // later: one of it may have called us
  board_->position(0, kHead);
  redraw();
}

std::optional<LiveText> StartScreen::live_of(const Tile &tile) const {
  const App *app = app_of(tile.id);
  const bool wanted = app && !tile.still && tile.size != TileSize::Small && (host_.wants(kStartLive) || app == &weather_);
  return wanted ? host_.live(*app) : std::nullopt;
}

void StartScreen::look_at_live() {
  if (!shown() || view_ != View::Tiles) return;
  for (AppTile *tile : tiles_)
    if (const Tile *kept = settings_.find(tile->id); kept && tile->id != StartSettings::kDesktop) tile->live(live_of(*kept));
}

void StartScreen::look_at_desks() {
  if (!shown() || !desks_->set(host_.wants(kStartWorkspaces) ? host_.desks() : std::vector<Desk>())) return;
  arrange();
  redraw();
}

void StartScreen::tick() {
  if (!shown() || !time_->look()) return;
  arrange();
  redraw();
}

void StartScreen::fill() {
  end_slide();
  color(ground_colour(settings_.background));  // another one in another theme
  arrange();
  let_go();
  // Later: one of them may have called us.
  while (board_->children() > 0) {
    N_Widget *old = board_->child(board_->children() - 1);
    board_->remove(old);
    Ntk::delete_widget(old);
  }
  left_.clear();
  tiles_.clear();
  heads_.clear();
  name_ = nullptr;  // it was one of them
  board_width_ = 0;
  N_Group *before = N_Group::current();
  board_->begin();

  switch (view_) {
    case View::Tiles:
      title_->copy_label(editing_ ? _("Move the tiles") : _("Start"));
      fill_tiles();
      break;
    case View::All:
      title_->copy_label(_("Programs"));
      fill_list(programs_by_category(apps_));
      break;
    case View::Found:
      title_->copy_label(_("Search"));
      fill_found();
      break;
  }
  board_->end();
  N_Group::current(before);
  scroll_to(offset_);
  redraw();
}

const App *StartScreen::app_of(const std::string &id) const {
  if (id == StartSettings::kDesktop) return &desktop_;
  if (id == StartSettings::kWeather) return &weather_;
  const App *app = apps_.get(id);
  return app ? app : found(id);
}

AppTile &StartScreen::add_app(const App &app) {
  auto *tile = new AppTile(app, view_ != View::Tiles, backdrop_);
  tile->on([this, tile] { press(std::string(tile->id), *tile); });
  tile->focused = [this](AppTile &t) {  // moved to with the keyboard
    if (t.x() < kMargin) scroll_to(offset_ + t.x() - kMargin);
    else if (t.x() + t.w() > w() - kMargin) scroll_to(offset_ + t.x() + t.w() - w() + kMargin);
  };
  tiles_.push_back(tile);
  return *tile;
}

void StartScreen::fill_tiles() {
  std::vector<Tile> tiles;  // those whose program is there
  std::ranges::copy_if(settings_.tiles, std::back_inserter(tiles),
                       [this](const Tile &t) { return app_of(t.id) != nullptr; });
  const std::vector<Place> places = place_tiles(tiles, rows());
  for (std::size_t i = 0; i < settings_.groups.size(); ++i) {
    auto *head = new QuietButton(backdrop_, kGroupColumns * kUnit - kGap, kHeading - kGap);
    head->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    head->labelfont(NTK_HELVETICA_BOLD);
    head->on([this, i, head] { group_menu(i, *head); });
    heads_.push_back(head);
  }
  place_heads(tiles, places);
  for (std::size_t i = 0; i < tiles.size(); ++i) {
    const Place &p = places[i];
    const bool desktop = tiles[i].id == StartSettings::kDesktop;
    AppTile &tile = add_app(*app_of(tiles[i].id));
    set_goal(tile, p);
    tile.resize(tile.goal_x, tile.goal_y, p.width * kUnit - kGap, p.height * kUnit - kGap);
    tile.editing(editing_);
    tile.edited = [this](AppTile &t, int event) { return edit_event(t, event); };
    tile.hue(tiles[i].hue.value_or(desktop ? Hue::Plain : icon_hue(app_of(tiles[i].id)->icon, tiles[i].id)));
    tile.icon_size(p.height == 1 ? 32 : p.height == 2 ? 56 : 128);
    if (desktop) tile.picture(screen_, Ntk::screen_scale(screen_num()));
    left_[&tile] = tile.goal_x;
    if (!desktop) tile.live(live_of(tiles[i]));
    board_width_ = std::max(board_width_, tile.goal_x + tile.w() + kMargin);
  }
}

void StartScreen::set_goal(AppTile &tile, const Place &place) const {
  tile.goal_x = page_x(place.column / kGroupColumns) + place.column % kGroupColumns * kUnit;
  tile.goal_y = board_->y() + heads() + place.row * kUnit;
}

int StartScreen::page_x(int page) const { return kMargin + page * (kGroupColumns * kUnit + kGroupGap); }

int StartScreen::heads() const {
  return std::ranges::any_of(settings_.groups, [](const std::string &name) { return !name.empty(); }) ? kHeading : 0;
}

int StartScreen::rows() const { return (board_->h() - heads()) / kUnit; }

// Each above the first of its tiles.
void StartScreen::place_heads(const std::vector<Tile> &tiles, const std::vector<Place> &places) {
  for (std::size_t i = 0; i < heads_.size(); ++i) {
    N_Button *head = heads_[i];
    const auto first = std::ranges::find(tiles, i, &Tile::group);
    const std::string name = i < settings_.groups.size() ? settings_.groups[i] : "";
    if (first == tiles.end() || name.empty()) {
      head->hide();
      left_[head] = 0;
      continue;
    }
    head->copy_label(shortened(name, head->w() - 2 * kGap).c_str());
    left_[head] = page_x(places[static_cast<std::size_t>(first - tiles.begin())].column / kGroupColumns);
    head->position(left_[head] - offset_, board_->y());
    head->show();
  }
}

void StartScreen::add_heading(const std::string &text, int x, int y, int width) {
  auto *heading = new N_Box(x, y, width, kHeading);
  heading->copy_label(text.c_str());
  heading->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  heading->labelfont(NTK_HELVETICA_BOLD);
  heading->labelcolor(N_Relief::color(RELIEF_TEXT));
  left_[heading] = x;
}

void StartScreen::fill_list(
    const std::vector<std::pair<std::string, std::vector<const App *>>> &groups) {
  int x = kMargin, y = board_->y();
  const int bottom = board_->y() + board_->h();
  const auto next_column = [&] {
    x += kListWidth + kGap;
    y = board_->y();
  };
  for (const auto &[name, apps] : groups) {
    // A heading never stands alone at the bottom.
    if (y > board_->y() && y + kHeading + kRow > bottom) next_column();
    if (!name.empty()) {
      add_heading(name, x + 10, y, kListWidth - 10);
      y += kHeading;
    }
    for (const App *app : apps) {
      if (y + kRow > bottom && y > board_->y()) next_column();
      AppTile &tile = add_app(*app);
      tile.resize(x, y, kListWidth, kRow - 4);
      tile.icon_size(kListIcon);
      left_[&tile] = x;
      y += kRow;
    }
    y += kGap;
  }
  board_width_ = x + kListWidth + kMargin;
}

// There is only one direction to go, whichever the wheel turns.
void StartScreen::glide_to(int offset) {
  if (N_Relief::reduced_motion()) return scroll_to(offset);
  goal_offset_ = std::clamp(offset, 0, std::max(board_width_ - board_->w(), 0));
  Ntk::remove_timeout(on_scroll, this);
  on_scroll(this);
}

void StartScreen::on_scroll(void *data) {
  auto *self = static_cast<StartScreen *>(data);
  const int rest = self->goal_offset_ - self->offset_;
  if (rest == 0) return;
  const int step = static_cast<int>(rest * kScrollPart);
  self->move_board(self->offset_ + (step != 0 ? step : rest > 0 ? 1 : -1));
  Ntk::add_timeout(kScrollFrame, on_scroll, data);
}

void StartScreen::scroll_to(int offset) {
  Ntk::remove_timeout(on_scroll, this);
  move_board(offset);
  goal_offset_ = offset_;
}

void StartScreen::move_board(int offset) {
  const int most = std::max(board_width_ - board_->w(), 0);
  offset_ = std::clamp(offset, 0, most);
  for (int i = 0; i < board_->children(); ++i) {
    N_Widget *child = board_->child(i);
    child->position(left_[child] - offset_, child->y());
  }
  backdrop_.shift(most > 0 ? Backdrop::kSpare * offset_ / most : 0);
  if (most > 0) {
    bar_->value(offset_, board_->w(), 0, board_width_);
    bar_->linesize(kUnit);
    bar_->show();
  } else {
    bar_->hide();
  }
  redraw();
}

void StartScreen::draw() {
  backdrop_.prepare(settings_.pattern, settings_.background, w(), h());
  if (damage() & ~NTK_DAMAGE_CHILD) {
    backdrop_.draw(0, 0, w(), h());
    draw_children();
  } else {
    N_Shell_Window::draw();  // the children that changed; they put back what is behind them
  }
}

int StartScreen::handle(int event) {
  if (name_) {
    if (event == NTK_KEYBOARD && Ntk::event_key() == NTK_Escape) {
      end_naming(false);
      return 1;
    }
    if (event == NTK_PUSH && !Ntk::event_inside(name_)) {
      end_naming(true);
      return 1;  // the tiles are other ones now
    }
  }
  if (event == NTK_MOUSEWHEEL) {
    end_slide();
    glide_to(goal_offset_ + (Ntk::event_dy() + Ntk::event_dx()) * kUnit);
    return 1;
  }
  if ((event == NTK_KEYBOARD || event == NTK_SHORTCUT) &&
      (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter))
    if (auto *tile = dynamic_cast<AppTile *>(Ntk::focus())) {
      press(std::string(tile->id), *tile);
      return 1;
    }
  if (N_Shell_Window::handle(event)) return 1;
  if (event == NTK_KEYBOARD || event == NTK_SHORTCUT) {
    // Typing anywhere searches.
    const char *text = Ntk::event_text();
    if (Ntk::focus() != search_ && text && static_cast<unsigned char>(text[0]) > ' ' &&
        !(Ntk::event_state() & (NTK_CTRL | NTK_ALT | NTK_META))) {
      search_->take_focus();
      return search_->handle(NTK_KEYBOARD);
    }
  }
  if (event == NTK_PUSH) return pushed_beside_ = true;
  if (event == NTK_RELEASE) {
    // The press may have been for a menu or the picker, which it closed.
    if (!std::exchange(pushed_beside_, false)) return 1;
    if (Ntk::event_button() == NTK_RIGHT_MOUSE) open_own_menu();
    else if (editing_) edit(false);
    return 1;  // one leaves by the tile of the desktop, a key, or the taskbar
  }
  return 0;
}

void StartScreen::press(const std::string &id, AppTile &tile) {
  if (Ntk::event() == NTK_RELEASE && Ntk::event_button() == NTK_RIGHT_MOUSE)
    return open_context(id, tile);
  if (found(id)) return open_found(id);
  if (id == StartSettings::kWeather) {
    close();
    return host_.open_weather();
  }
  const App *app = apps_.get(id);
  close();
  if (app) host_.start(*app);
}

void StartScreen::open_context(const std::string &id, AppTile &tile) {
  const App *app = app_of(id);
  if (!app) return;
  if (Menu of_found; found_menu(of_found, id)) return open_menu(of_found, tile);
  bool changed = false;
  const auto keep = [&] {
    store();
    changed = true;
  };
  Menu menu;
  const bool pinned = settings_.contains(id);
  menu.add(pinned ? _("Remove from Start") : _("Keep on Start"), pinned ? "list-remove-symbolic" : "list-add-symbolic", [&] {
    if (pinned) remove(id);
    else settings_.toggle(id);
    keep();
  });
  if (pinned && view_ == View::Tiles) {
    menu.begin(_("Size"), first_icon({"zoom-in-symbolic"}, kMenuIcon));
    const Tile now = *settings_.find(id);
    for (const auto &[size, name] :
         {std::pair{TileSize::Small, _("Small")}, std::pair{TileSize::Medium, _("Medium")},
          std::pair{TileSize::Wide, _("Wide")}, std::pair{TileSize::Large, _("Large")}})
      menu.add_check(name, size == now.size, [&, size] {
        settings_.find(id)->size = size;
        keep();
      });
    menu.end();
    menu.begin(_("Colour"), first_icon({"preferences-color-symbolic"}, kMenuIcon));
    menu.add_check(_("Like its icon"), !now.hue, [&] {
      settings_.find(id)->hue.reset();
      keep();
    });
    for (const HueInfo &hue : kHues)
      menu.add_check(hue_label(hue.hue), now.hue == hue.hue, [&] {
        settings_.find(id)->hue = hue.hue;
        keep();
      });
    menu.end();
    add_group_menu(menu, id, keep);
    if (app != &desktop_ && app != &weather_ && now.size != TileSize::Small)
      menu.add_check(_("Shows what is new"), !now.still, [&] {
        Tile *kept = settings_.find(id);
        kept->still = !kept->still;
        keep();
      });
  }
  std::string to_edit;
  if (app != &desktop_ && app != &weather_) {
    menu.divider();
    if (!is_bookmark(id)) {
      host_.add_actions(*app, menu);
      add_start_switch(menu, *app);
      add_store_entry(menu, *app);
    }
    menu.add(_("Edit…"), "document-edit-symbolic", [&] { to_edit = id; });
  }
  menu_open_ = true;
  menu.show_at(tile);
  menu_open_ = false;
  if (std::exchange(fill_later_, false) || changed) fill();
  if (!to_edit.empty()) edit_app(to_edit);
}

void StartScreen::open_style() {
  if (!picker_) {
    N_Group::current(nullptr);
    picker_ = std::make_unique<StylePicker>(settings_.pattern, settings_.background,
                                            [this] { restyle(); });
  }
  picker_->popup(style_);
}

void StartScreen::restyle() {
  store();
  color(ground_colour(settings_.background));
  redraw();
}

void StartScreen::open_power() {
  Menu menu;
  host_.add_power(menu);
  open_menu(menu, *power_);
}

// Of the start screen itself, for a right click beside the programs.
void StartScreen::open_own_menu() {
  Menu menu;
  menu.add(view_ == View::Tiles ? _("All programs") : _("Tiles"), "view-app-grid-symbolic", [this] {
    search_->value("");
    show_view(view_ == View::Tiles ? View::All : View::Tiles);
  });
  if (view_ == View::Tiles && !editing_) menu.add(_("Move the tiles"), "document-edit-symbolic", [this] { edit(true); });
  if (view_ == View::Tiles && !editing_) {
    menu.begin(_("New bookmark"), first_icon({"bookmark-new-symbolic", "list-add-symbolic"}, kMenuIcon));
    menu.add(_("Of a folder…"), "folder-symbolic", [this] { bookmark_folder(); });
    menu.add(_("Of an address…"), "web-browser-symbolic", [this] { bookmark_address(); });
    menu.end();
  }
  menu.add(_("New program…"), "list-add-symbolic", [this] { make_app(); });
  add_hidden_menu(menu);
  menu.add(_("Pattern and colour"), "preferences-color-symbolic", [this] { open_style(); });
  keep_menu(menu, StartSettings::kDesktop, _("Keep the desktop on Start"), "user-desktop-symbolic");
  keep_menu(menu, StartSettings::kWeather, _("Keep the weather on Start"), "weather-few-clouds-symbolic");
  menu.divider();
  host_.add_power(menu);
  menu_open_ = true;
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 1, 1);
  menu_open_ = false;
}

// The tiles that are no programs, unless they are there.
void StartScreen::keep_menu(Menu &menu, const char *id, const char *text, const char *symbol) {
  if (settings_.contains(id)) return;
  menu.add(text, symbol, [this, id] {
    settings_.toggle(id);
    store();
    fill();
  });
}

void StartScreen::open_menu(Menu &menu, const N_Widget &at) {
  menu_open_ = true;
  menu.show_at(at);
  menu_open_ = false;
  if (std::exchange(fill_later_, false) && shown()) fill();
}

}  // namespace nde
