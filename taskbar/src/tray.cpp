// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "tray.hpp"

#include <NTK/N_Button.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "i18n.hpp"
#include "icons.hpp"
#include "menus.hpp"

namespace nde {

namespace {
constexpr int kCell = 30, kIcon = 20;
constexpr int kMore = 22;
constexpr int kMaxShown = 8;
}  // namespace

class TrayButton : public N_Button {
 public:
  explicit TrayButton(TrayItems::Item shown) : N_Button(0, 0, kCell, 10), item(std::move(shown)) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
    visible_focus(0);
    refresh();
  }

  void refresh() {
    const std::string &text = item->tooltip.empty() ? item->title : item->tooltip;
    copy_tooltip(text.empty() ? nullptr : text.c_str());
    N_Image *icon = find_icon(item->icon, kIcon);
    std::unique_ptr<N_RGB_Image> picture;
    if (!icon && !item->pixels.pixels.empty()) {
      const IconPixels &p = item->pixels;
      const N_RGB_Image borrowed(p.pixels.data(), p.width, p.height, 4);
      picture.reset(static_cast<N_RGB_Image *>(borrowed.copy()));  // with pixels of its own
      picture->scale(kIcon, kIcon, 1, 1);
      icon = picture.get();
    }
    image(icon ? icon : generic_icon(kIcon));
    picture_ = std::move(picture);  // only now: the old one was in use
    redraw();
  }

  const TrayItems::Item item;
  std::function<void(int steps, bool horizontal)> scrolled;

  int handle(int event) override {
    if (event == NTK_MOUSEWHEEL) {
      if (Ntk::event_dy() != 0) scrolled(-Ntk::event_dy(), false);
      if (Ntk::event_dx() != 0) scrolled(Ntk::event_dx(), true);
      return 1;
    }
    return N_Button::handle(event);
  }

 protected:
  void draw() override {
    N_Button::draw();
    if (!item->attention) return;
    constexpr int kLight = 6;
    n_color(N_Relief::color(RELIEF_WARNING));
    n_pie(x() + w() - kLight - 3, y() + 5, kLight, kLight, 0, 360);
  }

 private:
  std::unique_ptr<N_RGB_Image> picture_;
};

Tray::Tray(std::function<void()> changed)
    : N_Group(0, 0, 0, 10), changed_(std::move(changed)), embedded_([this] { update(); }) {
  resizable(nullptr);
  more_ = new N_Button(0, 0, kMore, 10);
  N_Relief::style(more_, RELIEF_STYLE_QUIET);
  more_->visible_focus(0);
  more_->on([this] {
    all_ = !all_;
    changed_();
  });
  end();
  try {
    items_ = std::make_unique<TrayItems>([this] { update(); });
  } catch (const std::runtime_error &error) {
    std::fprintf(stderr, "nexo-taskbar: %s\n", error.what());
  }
}

Tray::~Tray() { Ntk::remove_timeout(show_menu, this); }

void Tray::open(xcb_window_t bar) {
  unsigned char r = 0, g = 0, b = 0;
  Ntk::get_color(N_Relief::rgb(RELIEF_PLANE), r, g, b);
  embedded_.open(bar, static_cast<std::uint32_t>(r << 16 | g << 8 | b));
}

void Tray::update() {
  if (menu_open_) {  // its button has to stay
    update_later_ = true;
    return;
  }
  std::vector<TrayButton *> old = std::move(buttons_);
  buttons_.clear();
  if (items_)
    for (const TrayItems::Item &item : items_->all()) {
      if (!item->ready) continue;
      const auto it = std::ranges::find(old, item, &TrayButton::item);
      TrayButton *button = nullptr;
      if (it != old.end()) {
        button = *it;
        old.erase(it);
        button->refresh();
      } else {
        begin();
        button = new TrayButton(item);
        end();
        button->on([this, button] { press(*button); });
        button->scrolled = [this, button](int steps, bool horizontal) {
          items_->scroll(button->item, steps, horizontal);
        };
      }
      buttons_.push_back(button);
    }
  for (TrayButton *button : old) {
    button->hide();
    Ntk::delete_widget(button);
  }
  changed_();
}

int Tray::wanted_length() const {
  const auto passive = static_cast<int>(
      std::ranges::count_if(buttons_, [](const TrayButton *b) { return b->item->passive; }));
  const int total = embedded_.count() + static_cast<int>(buttons_.size());
  const int calm = std::min(total - passive, kMaxShown);
  const int count = all_ ? total : calm;
  return count * kCell + (total > calm ? kMore : 0);
}

void Tray::arrange(int along, int across, int thick, bool vertical) {
  vertical_ = vertical;
  const auto put = [&](N_Widget &w, int at, int length) {
    if (vertical) w.resize(across, at, thick, length);
    else w.resize(at, across, length, thick);
  };
  put(*this, along, wanted_length());
  const auto passive = static_cast<int>(
      std::ranges::count_if(buttons_, [](const TrayButton *b) { return b->item->passive; }));
  const int total = embedded_.count() + static_cast<int>(buttons_.size());
  hidden_ = total - std::min(total - passive, kMaxShown);
  int at = along;
  if (hidden_ > 0) {
    put(*more_, at, kMore);
    more_->copy_label(vertical ? all_ ? "▾" : "▴" : all_ ? "›" : "‹");
    more_->copy_tooltip(all_ ? _("Hide icons") : _("Show hidden icons"));
    more_->show();
    at += kMore;
  } else {
    more_->hide();
  }
  int room = all_ ? total : kMaxShown;
  // Their windows are placed in real pixels, which are larger on a scaled screen.
  const double scale = window() ? Ntk::screen_scale(window()->screen_num()) : 1;
  const auto pixels = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
  for (int i = 0; i < embedded_.count(); ++i) {
    const bool seen = room-- > 0;
    const int first = pixels(at + (kCell - kIcon) / 2), second = pixels(across + (thick - kIcon) / 2);
    embedded_.place(i, vertical ? second : first, vertical ? first : second, seen ? pixels(kIcon) : 0);
    if (seen) at += kCell;
  }
  for (TrayButton *b : buttons_) {
    const bool seen = (all_ || !b->item->passive) && room > 0;
    if (!seen) {
      b->hide();
      continue;
    }
    --room;
    put(*b, at, kCell);
    b->show();
    at += kCell;
  }
  init_sizes();
}

void Tray::press(TrayButton &button) {
  const TrayItems::Item item = button.item;
  const int x = Ntk::event_x_root(), y = Ntk::event_y_root();
  switch (Ntk::event_button()) {
    case NTK_RIGHT_MOUSE:
      if (item->menu.empty()) items_->ask_for_menu(item, x, y);
      else open_menu(item);
      break;
    case NTK_MIDDLE_MOUSE:
      items_->click(item, TrayItems::Click::Middle, x, y, [] {});
      break;
    default:
      items_->click(item, TrayItems::Click::Left, x, y,
                    [this, weak = std::weak_ptr(item)] {
                      if (const auto now = weak.lock()) open_menu(now);
                    });
  }
}

void Tray::open_menu(const TrayItems::Item &item) {
  items_->load_menu(item, [this, weak = std::weak_ptr(item)](std::vector<TrayMenuEntry> entries) {
    menu_item_ = weak.lock();
    menu_ = std::move(entries);
    // Not from in here: a menu has an event loop of its own.
    Ntk::remove_timeout(show_menu, this);
    Ntk::add_timeout(0, show_menu, this);
  });
}

void Tray::show_menu(void *data) {
  auto *self = static_cast<Tray *>(data);
  const TrayItems::Item item = std::move(self->menu_item_);
  const std::vector<TrayMenuEntry> entries = std::move(self->menu_);
  const auto it = std::ranges::find(self->buttons_, item, &TrayButton::item);
  if (!item || it == self->buttons_.end() || self->menu_open_ || Ntk::grab()) return;
  Menu menu;
  const std::function<void(const std::vector<TrayMenuEntry> &)> add =
      [&](const std::vector<TrayMenuEntry> &list) {
        for (const TrayMenuEntry &entry : list) {
          if (entry.separator) {
            menu.divider();
          } else if (!entry.children.empty()) {
            menu.begin(entry.label, find_icon(entry.icon, kMenuIcon));
            add(entry.children);
            menu.end();
          } else {
            const auto run = [self, item, id = entry.id] { self->items_->choose(item, id); };
            if (entry.can_check) menu.add_check(entry.label, entry.checked, run);
            else menu.add(entry.label, run, find_icon(entry.icon, kMenuIcon));
            if (!entry.enabled) menu.disable_last();
          }
        }
      };
  add(entries);
  self->menu_open_ = true;
  // Beside the bar, or above or below it.
  if (self->vertical_) menu.show_at(self->window()->x_root() > 0 ? 0 : self->window()->w(), (*it)->y(), 1, 1);
  else menu.show((*it)->x(), self->window()->h());
  self->menu_open_ = false;
  if (std::exchange(self->update_later_, false)) self->update();
}

}  // namespace nde
