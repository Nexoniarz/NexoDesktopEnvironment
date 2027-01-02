// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A folder that is open: in a tab, or beside another one.
#pragma once

#include <NTK/N_Task.H>

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "command.hpp"
#include "file_view.hpp"
#include "shared.hpp"

namespace nexo {

struct Pane {
  Pane() = default;
  ~Pane() {
    loading.cancel();
    stop_finding();
  }
  Pane(const Pane &) = delete;
  Pane &operator=(const Pane &) = delete;

  void stop_finding() {
    *stop = true;
    finding.cancel();
    is_finding = is_looking = false;
  }

  FileView *view = nullptr;  // the window has it
  Place place;
  std::vector<Place> back, forward;
  std::vector<Item> all;    // before the filter
  std::vector<Item> found;  // in the folders below
  std::string filter;
  int error = 0;
  FileView::Paths select_next;
  std::filesystem::path name_next;
  std::filesystem::file_time_type time{};
  N_Task loading, finding;
  std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
  bool is_finding = false;
  std::uint64_t free = 0;
  bool tried = false;    // to connect the server that is shown
  std::string trouble;   // why the network can't be shown
  std::unique_ptr<nde::Command> listing;
  std::vector<Item> computers;  // that were found besides, in the whole network
  bool is_looking = false;      // for them
};

struct Tab {
  std::vector<std::unique_ptr<Pane>> panes;  // one, or two side by side
  std::size_t at = 0;                        // the one that is used
  Pane &here() const { return *panes.at(at); }
};

}  // namespace nexo
