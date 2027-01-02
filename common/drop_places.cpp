// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "drop_places.hpp"

#include <NTK/N_Widget.H>
#include <NTK/Ntk.H>

#include <cstddef>
#include <string>
#include <utility>

#include "file_work.hpp"

namespace nde {

void DropPlaces::mark(int place, N_Widget &widget) {
  if (std::exchange(over_, place) != place) widget.redraw();
}

std::optional<int> DropPlaces::handle(int event, int place, N_Widget &widget) {
  if (!host_.takes) return std::nullopt;
  switch (event) {
    case NTK_DND_ENTER: case NTK_DND_DRAG:
      mark(place >= 0 && host_.takes(place) ? place : -1, widget);
      return over_ >= 0 ? 1 : 0;
    case NTK_DND_LEAVE: mark(-1, widget); return 1;
    case NTK_DND_RELEASE: return over_ >= 0 ? 1 : 0;  // what it is comes with the next event
    case NTK_PASTE: {
      const int on = over_;
      mark(-1, widget);
      if (on < 0) return std::nullopt;
      const auto files = files_from_addresses(std::string(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())));
      if (!files.empty()) host_.drop(on, files);
      return 1;
    }
    default: return std::nullopt;
  }
}

}  // namespace nde
