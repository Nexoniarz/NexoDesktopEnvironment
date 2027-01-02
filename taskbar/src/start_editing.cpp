// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The start screen while its tiles are changed with the mouse: one that is held for a moment, or
// pulled, goes with the pointer and stays where it is let go. Only those in its way make room.
#include <NTK/N_Box.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "i18n.hpp"
#include "start_screen.hpp"

namespace nde {

namespace {

constexpr double kHold = 0.45;         // seconds on a tile until it can be moved
constexpr int kPull = 8;               // or this far, in pixels
constexpr double kStep = 1.0 / 120;    // seconds
constexpr double kPart = 0.2;          // of the way that is left, in each step
constexpr int kEdge = 48, kScroll = 10;  // near an edge the board moves, by this much in each step

// The next place on the way; gets there.
int nearer(int now, int goal) {
  const double way = (goal - now) * kPart;
  return now + static_cast<int>(way > 0 ? std::ceil(way) : std::floor(way));
}

}  // namespace

void StartScreen::edit(bool on) {
  if (on == editing_) return;
  editing_ = on;
  if (!on) return fill();  // in their new order for the keyboard too
  // Not filled again: one of the tiles may be held.
  for (AppTile *tile : tiles_) tile->editing(true);
  title_->copy_label(_("Move the tiles"));
  arrange();
  redraw();
}

void StartScreen::leave() {
  if (name_) end_naming(false);
  else if (editing_) edit(false);
  else close();
}

void StartScreen::store() {
  if (!settings_.save()) Ntk::warning("cannot write the start screen's configuration");
}

bool StartScreen::edit_event(AppTile &tile, int event) {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  if (event == NTK_PUSH) {
    if (Ntk::event_button() != NTK_LEFT_MOUSE) return false;
    let_go();
    held_ = &tile;
    held_x_ = x;
    held_y_ = y;
    sign_ = editing_ ? tile.sign_at(x, y) : AppTile::Sign::Nowhere;
    if (sign_ == AppTile::Sign::Nowhere) Ntk::add_timeout(kHold, on_hold, this);
    return editing_;
  }
  if (held_ != &tile) return false;
  if (event == NTK_DRAG) {
    if (sign_ != AppTile::Sign::Nowhere) return true;
    if (!picked_ && std::max(std::abs(x - held_x_), std::abs(y - held_y_)) > kPull) pick();
    if (picked_) drag();
    return picked_ || editing_;
  }
  Ntk::remove_timeout(on_hold, this);
  held_ = nullptr;
  if (const auto sign = std::exchange(sign_, AppTile::Sign::Nowhere); sign != AppTile::Sign::Nowhere) {
    if (tile.sign_at(x, y) == sign) use_sign(tile.id, sign);
    return true;
  }
  if (!picked_) return editing_;
  drop();
  return true;
}

void StartScreen::use_sign(const std::string &id, AppTile::Sign sign) {
  if (sign == AppTile::Sign::Remove) {
    remove(id);
  } else if (Tile *tile = settings_.find(id)) {
    switch (tile->size) {
      case TileSize::Small: resize_tile(id, TileSize::Medium); break;
      case TileSize::Medium: resize_tile(id, TileSize::Wide); break;
      case TileSize::Wide: resize_tile(id, TileSize::Large); break;
      case TileSize::Large: resize_tile(id, TileSize::Small); break;
    }
  }
  store();
  fill();
}

void StartScreen::on_hold(void *self) {
  auto *start = static_cast<StartScreen *>(self);
  if (start->held_ && !start->picked_) start->pick();
}

void StartScreen::pick() {
  Ntk::remove_timeout(on_hold, this);
  picked_ = held_;
  keep_places(true);
  tiles_before_ = settings_.tiles;
  shown_before_.clear();
  for (const AppTile *tile : tiles_) shown_before_.push_back(*settings_.find(tile->id));
  places_before_ = places_;
  const auto own = static_cast<std::size_t>(std::ranges::find(tiles_, picked_) - tiles_.begin());
  goal_ = places_[own].spot();
  goal_page_ = {shown_before_[own].group, goal_.column / kGroupColumns};
  held_x_ -= picked_->x();  // from now on inside it
  held_y_ -= picked_->y();
  picked_->value(0);  // it was pressed, and isn't used by that
  edit(true);
  picked_->lifted(true);
  board_->add(picked_);  // the last one is above the others
}

void StartScreen::drag() {
  const int left = Ntk::event_x() - held_x_ + offset_, top = Ntk::event_y() - held_y_;
  move_tile(*picked_, left, top);
  start_gliding();  // also for the edges

  // The column of tiles below its middle; in the space behind a group it begins another one of that.
  constexpr int kColumn = kGroupColumns * kTileUnit;
  const int middle = std::max(left + picked_->w() / 2 - kStartMargin, 0);
  const int page = middle / (kColumn + kGroupGap);
  const bool behind = middle % (kColumn + kGroupGap) >= kColumn;
  const Page goal_page = page_at(shown_before_, places_before_, page, behind);
  // The nearest cell: for all but small ones, of the grid of medium ones.
  const int step = (picked_->w() < 2 * kTileUnit - kTileGap ? 1 : 2), unit = step * kTileUnit;
  const auto nearest = [&](int pixels) { return std::max(pixels + unit / 2, 0) / unit * step; };
  const int column = behind ? 0 : std::min(nearest(left - page_x(page)), kGroupColumns - 1);
  const Spot goal{goal_page.number * kGroupColumns + column, nearest(top - board_->y() - heads())};
  if (std::exchange(goal_, goal) == goal && goal_page == goal_page_) return;
  goal_page_ = goal_page;
  settings_.tiles = tiles_before_;
  settings_.put(picked_->id, goal_page.group, goal, rows());
  place_again();
}

// They were only in an order as long as nobody had moved one.
void StartScreen::keep_places(bool all) {
  bool changed = false;
  for (std::size_t i = 0; i < places_.size(); ++i) {
    Tile *tile = settings_.find(tiles_[i]->id);
    if (!tile || (tile->spot && !all)) continue;
    changed = changed || tile->spot != places_[i].spot();
    tile->spot = places_[i].spot();
  }
  if (changed) store();
}

void StartScreen::resize_tile(const std::string &id, TileSize size) {
  keep_places(true);
  Tile *tile = settings_.find(id);
  if (!tile) return;
  tile->size = size;
  if (tile->spot) settings_.put(id, tile->group, *tile->spot, rows());
  settings_.tidy();
}

void StartScreen::drop() {
  AppTile &tile = *std::exchange(picked_, nullptr);
  tile.lifted(false);
  settings_.tidy();  // its old group may be empty now
  store();
  place_again();
  scroll_to(offset_);  // there may be less to scroll
}

void StartScreen::let_go() {
  Ntk::remove_timeout(on_hold, this);
  Ntk::remove_timeout(on_glide, this);
  gliding_ = false;
  held_ = nullptr;
  sign_ = AppTile::Sign::Nowhere;
  if (!std::exchange(picked_, nullptr)) return;
  store();
}

// Finds out where they belong now, in the order of the settings.
void StartScreen::place_again() {
  std::vector<Tile> tiles;
  std::vector<AppTile *> sorted;
  for (const Tile &tile : settings_.tiles) {
    const auto it = std::ranges::find(tiles_, tile.id, &AppTile::id);
    if (it == tiles_.end()) continue;  // its program isn't there
    tiles.push_back(tile);
    sorted.push_back(*it);
  }
  tiles_ = std::move(sorted);
  places_ = place_tiles(tiles, rows());
  place_heads(tiles, places_);
  redraw();
  board_width_ = 0;
  for (std::size_t i = 0; i < tiles_.size(); ++i) {
    set_goal(*tiles_[i], places_[i]);
    board_width_ = std::max(board_width_, tiles_[i]->goal_x + tiles_[i]->w() + kStartMargin);
  }
  if (picked_) board_width_ += kGroupColumns * kTileUnit + kGroupGap;  // one can go behind all
  start_gliding();
}

// Draws only what has changed: it can be a large screen.
void StartScreen::move_tile(AppTile &tile, int x, int y) {
  damage(NTK_DAMAGE_ALL, tile.x(), tile.y(), tile.w(), tile.h());
  left_[&tile] = x;
  tile.position(x - offset_, y);
  damage(NTK_DAMAGE_ALL, tile.x(), tile.y(), tile.w(), tile.h());
}

void StartScreen::start_gliding() {
  if (std::exchange(gliding_, true)) return;
  Ntk::add_timeout(kStep, on_glide, this);
}

void StartScreen::on_glide(void *self) {
  auto *start = static_cast<StartScreen *>(self);
  if (start->glide()) Ntk::repeat_timeout(kStep, on_glide, self);
  else start->gliding_ = false;
}

bool StartScreen::glide() {
  bool moving = false;
  const bool still = N_Relief::reduced_motion();
  for (AppTile *tile : tiles_) {
    const int x = left_[tile], y = tile->y();
    if (tile == picked_ || (x == tile->goal_x && y == tile->goal_y)) continue;
    move_tile(*tile, still ? tile->goal_x : nearer(x, tile->goal_x), still ? tile->goal_y : nearer(y, tile->goal_y));
    moving = true;
  }
  if (!picked_) return moving;
  const int at = picked_->x() + held_x_, before = offset_;
  if (at < kEdge) scroll_to(offset_ - kScroll);
  else if (at > w() - kEdge) scroll_to(offset_ + kScroll);
  if (offset_ == before) return moving;
  move_tile(*picked_, left_[picked_] + offset_ - before, picked_->y());  // stays under the pointer
  return true;
}

}  // namespace nde
