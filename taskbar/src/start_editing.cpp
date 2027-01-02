// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The start screen while its tiles are changed with the mouse: one that is held for a moment, or
// pulled, goes with the pointer, and the others make room.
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
      case TileSize::Small: tile->size = TileSize::Medium; break;
      case TileSize::Medium: tile->size = TileSize::Wide; break;
      case TileSize::Wide: tile->size = TileSize::Large; break;
      case TileSize::Large: tile->size = TileSize::Small; break;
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
  over_ = picked_->id;
  held_x_ -= picked_->x();  // from now on inside it
  held_y_ -= picked_->y();
  picked_->value(0);  // it was pressed, and isn't used by that
  edit(true);
  picked_->lifted(true);
  board_->add(picked_);  // the last one is above the others
}

void StartScreen::drag() {
  const int x = Ntk::event_x(), y = Ntk::event_y();
  move_tile(*picked_, x - held_x_ + offset_, y - held_y_);
  const auto under = std::ranges::find_if(tiles_, [&](const AppTile *t) {
    const int left = t->goal_x - offset_;
    return x >= left && x < left + t->w() && y >= t->goal_y && y < t->goal_y + t->h();
  });
  if (under != tiles_.end()) {
    // Once for each: a larger one may still be under the pointer when it has made room.
    if (std::exchange(over_, (*under)->id) != (*under)->id && *under != picked_) move_picked((*under)->id);
  } else {
    over_.clear();
    const AppTile &last = *tiles_.back();
    const int left = last.goal_x - offset_;
    if (&last != picked_ && (x > left + last.w() || (x >= left && y > last.goal_y + last.h()))) move_picked("");
  }
  start_gliding();  // also for the edges
}

void StartScreen::move_picked(const std::string &to) {
  settings_.move(picked_->id, to);
  place_again();
}

void StartScreen::drop() {
  AppTile &tile = *std::exchange(picked_, nullptr);
  tile.lifted(false);
  settings_.tidy();  // its old group may be empty now
  store();
  start_gliding();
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
  const std::vector<Place> places = place_tiles(tiles, rows());
  place_heads(tiles, places);
  redraw();
  board_width_ = 0;
  for (std::size_t i = 0; i < tiles_.size(); ++i) {
    set_goal(*tiles_[i], places[i]);
    board_width_ = std::max(board_width_, tiles_[i]->goal_x + tiles_[i]->w() + kStartMargin);
  }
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
