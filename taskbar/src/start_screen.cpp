// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "start_screen.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scrollbar.H>
#include <NTK/N_Search_Input.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "menus.hpp"
#include "portrait.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "window_pictures.hpp"

namespace nde {

namespace {

constexpr int kMargin = 64;
constexpr int kHead = 128;           // the title's part at the top
constexpr int kFoot = 80;
constexpr int kUnit = 78, kGap = 8;  // a small tile with the gap after it
constexpr int kGroupGap = 32;
constexpr int kRow = 48, kListWidth = 264, kHeading = 40;
constexpr int kListIcon = 28;
constexpr int kSearchWidth = 280;
constexpr int kKey = 44;
// It appears from a little below. Short: whoever opens it wants something else.
constexpr double kAppear = 0.18, kFrame = 1.0 / 120;  // seconds
constexpr int kRise = 40;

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

// A program, as a tile or as a line in a list.
class AppTile : public N_Button {
 public:
  AppTile(const App &app, bool line, const Backdrop &behind)
      : N_Button(0, 0, 10, 10), id(app.id), name_(app.name), icon_name_(app.icon), line_(line),
        behind_(behind) {
    N_Relief::style(this, line ? RELIEF_STYLE_QUIET : RELIEF_STYLE_KEY);
    copy_tooltip(name_.c_str());
  }

  void hue(Hue hue) {
    if (hue == Hue::Plain) return;  // a plain key
    color(static_cast<N_Color>(info(hue).rgb << 8));
    text_ = info(hue).dark_text ? NTK_BLACK : NTK_WHITE;
  }

  void icon_size(int size) {
    size_ = size;
    icon_ = find_icon(icon_name_, size);
    if (!icon_) icon_ = generic_icon(size);
  }

  // Shows this instead of its icon, as much of the middle as fits.
  void picture(const IconPixels &whole, double scale) {
    const int width = w() - 2 * kInside, height = h() - 2 * kInside - text_height();
    if (whole.pixels.empty() || width <= 0 || height <= 0) return;
    const double part = std::min(static_cast<double>(whole.width) / width, static_cast<double>(whole.height) / height);
    const int wide = std::clamp(static_cast<int>(width * part), 1, whole.width), high = std::clamp(static_cast<int>(height * part), 1, whole.height);
    const auto line = static_cast<std::size_t>(whole.width) * 4;
    const std::size_t from = static_cast<std::size_t>((whole.height - high) / 2) * line + static_cast<std::size_t>((whole.width - wide) / 2) * 4;
    const N_RGB_Image cut(whole.pixels.data() + from, wide, high, 4, static_cast<int>(line));
    const std::unique_ptr<N_Image> small(cut.copy(static_cast<int>(width * scale), static_cast<int>(height * scale)));
    const auto *drawn = dynamic_cast<const N_RGB_Image *>(small.get());
    if (!drawn || drawn->d() != 4) return;
    IconPixels now{drawn->data_w(), drawn->data_h(), {}};
    const int step = drawn->ld() != 0 ? drawn->ld() : drawn->data_w() * 4;
    for (int row = 0; row < now.height; ++row)
      now.pixels.insert(now.pixels.end(), drawn->array + row * step, drawn->array + row * step + now.width * 4);
    round_corners(now, kInside * scale);
    const N_RGB_Image borrowed(now.pixels.data(), now.width, now.height, 4);
    picture_.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
    picture_->scale(width, height, 0, 1);
  }

  const std::string id;
  std::function<void(AppTile &)> focused;

  int handle(int event) override {
    const int used = N_Button::handle(event);
    if (event == NTK_FOCUS && used && focused) focused(*this);
    return used;
  }

 protected:
  void draw() override {
    behind_.draw(x(), y(), w(), h());
    N_Button::draw();
    const int sink = value() ? 2 : 0;  // a pressed key goes down with what is on it
    const bool small = !line_ && w() < kUnit;
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(text_);
    constexpr N_Align kText = NTK_ALIGN_LEFT | NTK_ALIGN_CLIP | NTK_ALIGN_INSIDE;
    if (line_) {
      if (icon_) icon_->draw(x() + 10, y() + (h() - icon_->h()) / 2 + sink);
      const int left = x() + 10 + size_ + 12;
      const int room = x() + w() - left - 8;
      n_draw(shortened(name_, room).c_str(), left, y() + sink, room, h(), kText, nullptr, 0);
      return;
    }
    const int text = text_height();
    if (picture_) picture_->draw(x() + kInside, y() + kInside + sink);
    else if (icon_)
      icon_->draw(x() + (w() - icon_->w()) / 2, y() + (h() - text - icon_->h()) / 2 + sink);
    if (!small)
      n_draw(shortened(name_, w() - 24).c_str(), x() + 12, y() + h() - text - 8 + sink, w() - 24,
             text, kText, nullptr, 0);
  }

 private:
  static constexpr int kInside = 10;  // around the picture
  int text_height() const {
    if (line_ || w() < kUnit) return 0;
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    return n_height() + 6;
  }

  const std::string name_, icon_name_;
  std::unique_ptr<N_RGB_Image> picture_;
  const bool line_;
  const Backdrop &behind_;
  N_Color text_ = N_Relief::color(RELIEF_TEXT);
  N_Image *icon_ = nullptr;  // kept by find_icon()
  int size_ = 0;
};

StartScreen::StartScreen(const Apps &apps, std::filesystem::path file, Host host)
    : N_Shell_Window(800, 600), apps_(apps), settings_(std::move(file)), host_(std::move(host)) {
  copy_label(_("Start"));
  layer(OVERLAY);
  edges(EDGE_ALL);
  reserve(-1);
  keyboard(KEYBOARD_ALWAYS);
  screen(0);
  color(N_Relief::color(RELIEF_GROUND));
  callback([](N_Widget *w, void *) { static_cast<StartScreen *>(w)->close(); });  // Escape

  title_ = new N_Box(0, 0, 10, 10);
  title_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title_->labelsize(40);
  title_->labelcolor(N_Relief::color(RELIEF_TEXT));

  search_ = new SearchField(backdrop_);
  search_->placeholder(_("Search programs"));
  search_->when(NTK_WHEN_CHANGED | NTK_WHEN_ENTER_KEY_ALWAYS);
  search_->on([this] {
    if (Ntk::event_key() == NTK_Enter || Ntk::event_key() == NTK_KP_Enter) {
      if (view_ == View::Found && !tiles_.empty()) press(std::string(tiles_[0]->id), *tiles_[0]);
      return;
    }
    show_view(search_->size() > 0 ? View::Found : View::Tiles);
  });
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
    search_->value("");
    show_view(view_ == View::Tiles ? View::All : View::Tiles);
  });

  board_ = new N_Group(0, 0, 10, 10);
  board_->clip_children(1);
  board_->resizable(nullptr);
  board_->end();
  bar_ = new ScrollLine(backdrop_);
  bar_->on([this] { scroll_to(static_cast<int>(bar_->value())); });
  end();
  resizable(nullptr);
  desktop_.id = StartSettings::kDesktop;
  desktop_.name = _("Desktop");
  desktop_.icon = "user-desktop";
  if (!settings_.load()) choose_first_tiles();
  if (settings_.offer_desktop()) settings_.save();  // when it can't be written, it is there all the same
  color(ground_colour(settings_.background));
}

StartScreen::~StartScreen() { Ntk::remove_timeout(on_appear, this); }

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
  if (shown()) return;
  search_->value("");
  user_->look();
  view_ = View::Tiles;
  offset_ = 0;
  was_active_ = false;
  screen_ = {};
  if (settings_.contains(StartSettings::kDesktop)) {
    const int most = static_cast<int>(kGroupColumns * kUnit * Ntk::screen_scale(screen_num()));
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
  title_->resize(kMargin, 32, std::max(user_->x() - kMargin - kGap, 10), 60);
  more_->copy_label(view_ == View::Tiles ? _("All programs  ↓") : _("Tiles  ↑"));
  n_font(more_->labelfont(), more_->labelsize());
  int more = 0, height = 0;
  n_measure(more_->label(), more, height, 0);
  more_->resize(kMargin - 12, h() - kFoot + 20, more + 32, kKey);
  board_->resize(0, kHead, w(), h() - kHead - kFoot);
  bar_->resize(more_->x() + more_->w() + kMargin, h() - kFoot + 36,
               std::max(right - more_->x() - more_->w() - kMargin, 10), 12);
}

void StartScreen::show_view(View view) {
  if (view != view_) offset_ = 0;
  view_ = view;
  fill();
}

void StartScreen::fill() {
  color(ground_colour(settings_.background));  // another one in another theme
  arrange();
  // Later: one of them may have called us.
  while (board_->children() > 0) {
    N_Widget *old = board_->child(board_->children() - 1);
    board_->remove(old);
    Ntk::delete_widget(old);
  }
  left_.clear();
  tiles_.clear();
  board_width_ = 0;
  N_Group *before = N_Group::current();
  board_->begin();

  const auto by_name = [](const App *a, const App *b) {
    return std::strcoll(a->name.c_str(), b->name.c_str()) < 0;
  };
  switch (view_) {
    case View::Tiles:
      title_->copy_label(_("Start"));
      fill_tiles();
      break;
    case View::All:
      title_->copy_label(_("Programs"));
      fill_list(programs_by_category(apps_));
      break;
    case View::Found: {
      title_->copy_label(_("Search"));
      const std::string wanted = plain(search_->value());
      std::vector<const App *> first, others;  // names that begin with it come first
      for (const auto &[id, app] : apps_.all()) {
        if (!app.listed) continue;
        const auto at = plain(app.name).find(wanted);
        if (at == 0) first.push_back(&app);
        else if (at != std::string::npos ||
                 (!app.command.empty() && plain(app.command[0]).find(wanted) != std::string::npos))
          others.push_back(&app);
      }
      std::ranges::sort(first, by_name);
      std::ranges::sort(others, by_name);
      first.insert(first.end(), others.begin(), others.end());
      if (first.empty()) add_heading(_("Nothing found"), kMargin, board_->y(), kListWidth);
      else fill_list({{"", first}});
      break;
    }
  }
  board_->end();
  N_Group::current(before);
  scroll_to(offset_);
  redraw();
}

const App *StartScreen::app_of(const std::string &id) const { return id == StartSettings::kDesktop ? &desktop_ : apps_.get(id); }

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
  const std::vector<Place> places = place_tiles(tiles, board_->h() / kUnit);
  for (std::size_t i = 0; i < tiles.size(); ++i) {
    const Place &p = places[i];
    const bool desktop = tiles[i].id == StartSettings::kDesktop;
    AppTile &tile = add_app(*app_of(tiles[i].id));
    const int left = kMargin + p.column * kUnit + p.column / kGroupColumns * kGroupGap;
    tile.resize(left, board_->y() + p.row * kUnit, p.width * kUnit - kGap, p.height * kUnit - kGap);
    tile.hue(tiles[i].hue.value_or(desktop ? Hue::Plain : icon_hue(app_of(tiles[i].id)->icon, tiles[i].id)));
    tile.icon_size(p.height == 1 ? 32 : p.height == 2 ? 56 : 128);
    if (desktop) tile.picture(screen_, Ntk::screen_scale(screen_num()));
    left_.push_back(left);
    board_width_ = std::max(board_width_, left + tile.w() + kMargin);
  }
}

void StartScreen::add_heading(const std::string &text, int x, int y, int width) {
  auto *heading = new N_Box(x, y, width, kHeading);
  heading->copy_label(text.c_str());
  heading->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  heading->labelfont(NTK_HELVETICA_BOLD);
  heading->labelcolor(N_Relief::color(RELIEF_TEXT));
  left_.push_back(x);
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
      left_.push_back(x);
      y += kRow;
    }
    y += kGap;
  }
  board_width_ = x + kListWidth + kMargin;
}

void StartScreen::scroll_to(int offset) {
  const int most = std::max(board_width_ - board_->w(), 0);
  offset_ = std::clamp(offset, 0, most);
  for (int i = 0; i < board_->children(); ++i) {
    N_Widget *child = board_->child(i);
    child->position(left_[static_cast<std::size_t>(i)] - offset_, child->y());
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
  if (event == NTK_MOUSEWHEEL) {
    // There is only one direction to go, whichever the wheel turns.
    scroll_to(offset_ + (Ntk::event_dy() + Ntk::event_dx()) * kUnit);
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
    else close();
    return 1;
  }
  return 0;
}

void StartScreen::press(const std::string &id, AppTile &tile) {
  if (Ntk::event() == NTK_RELEASE && Ntk::event_button() == NTK_RIGHT_MOUSE)
    return open_context(id, tile);
  const App *app = apps_.get(id);
  close();
  if (app) host_.start(*app);
}

void StartScreen::open_context(const std::string &id, AppTile &tile) {
  const App *app = app_of(id);
  if (!app) return;
  bool changed = false;
  const auto store = [&] {
    if (!settings_.save()) Ntk::warning("cannot write the start screen's configuration");
    changed = true;
  };
  Menu menu;
  const bool pinned = settings_.contains(id);
  menu.add(pinned ? _("Remove from Start") : _("Keep on Start"), pinned ? "list-remove-symbolic" : "list-add-symbolic", [&] {
    settings_.toggle(id);
    store();
  });
  if (pinned && view_ == View::Tiles) {
    menu.begin(_("Size"), first_icon({"zoom-in-symbolic"}, kMenuIcon));
    const Tile now = *settings_.find(id);
    for (const auto &[size, name] :
         {std::pair{TileSize::Small, _("Small")}, std::pair{TileSize::Medium, _("Medium")},
          std::pair{TileSize::Wide, _("Wide")}, std::pair{TileSize::Large, _("Large")}})
      menu.add_check(name, size == now.size, [&, size] {
        settings_.find(id)->size = size;
        store();
      });
    menu.end();
    menu.begin(_("Colour"), first_icon({"preferences-color-symbolic"}, kMenuIcon));
    menu.add_check(_("Like its icon"), !now.hue, [&] {
      settings_.find(id)->hue.reset();
      store();
    });
    for (const HueInfo &hue : kHues)
      menu.add_check(hue_label(hue.hue), now.hue == hue.hue, [&] {
        settings_.find(id)->hue = hue.hue;
        store();
      });
    menu.end();
  }
  if (app != &desktop_) {
    menu.divider();
    host_.add_actions(*app, menu);
  }
  menu_open_ = true;
  menu.show_at(tile);
  menu_open_ = false;
  if (changed) fill();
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
  if (!settings_.save()) Ntk::warning("cannot write the start screen's configuration");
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
  menu.add(_("Pattern and colour"), "preferences-color-symbolic", [this] { open_style(); });
  if (!settings_.contains(StartSettings::kDesktop))
    menu.add(_("Keep the desktop on Start"), "user-desktop-symbolic", [this] {
      settings_.toggle(StartSettings::kDesktop);
      if (!settings_.save()) Ntk::warning("cannot write the start screen's configuration");
      fill();
    });
  menu.divider();
  host_.add_power(menu);
  menu_open_ = true;
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 1, 1);
  menu_open_ = false;
}

void StartScreen::open_menu(Menu &menu, const N_Widget &at) {
  menu_open_ = true;
  menu.show_at(at);
  menu_open_ = false;
}

}  // namespace nde
