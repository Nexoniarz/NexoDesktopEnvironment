// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window of the task manager.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_Task.H>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "apps.hpp"
#include "performance.hpp"
#include "settings_client.hpp"
#include "table.hpp"
#include "usage.hpp"
#include "windows.hpp"

class N_Box;
class N_Button;
class N_Input;

namespace nde {
class SideList;
}

namespace nexo {

class MonitorWindow : public N_Double_Window {
 public:
  MonitorWindow();
  ~MonitorWindow() override;

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  enum class Page { Processes, Performance, Details, Startup };
  enum Sort { ByName, ByState, ByProcessor, ByMemory, ByDisk, ByGraphics, ByNumber, ByOwner, ByCommand };
  struct Order {
    int by = ByName;
    bool down = false;
  };
  // What was asked to end, and when we say that it doesn't.
  struct Ending {
    std::string name;
    std::vector<Key> processes;
    std::chrono::steady_clock::time_point until;
  };

  void read_options();
  void save_options() const;
  void place();
  void show_page(int page);
  void tick();
  static void on_tick(void *self);
  void take(std::shared_ptr<Snapshot> snapshot);
  void refill();
  void fill_processes();
  void fill_details();
  bool matches(const Running &r, const std::string &name = {}) const;
  Table &table() { return page_ == Page::Details ? *details_ : *processes_; }

  void sort(int column);
  void open_menu(int x, int y);
  void more_menu();
  std::vector<Key> under(const Key &key) const;  // the processes a line stands for
  std::string name_of(const Key &key) const;
  const Running *find(const Key &key) const;
  bool may(const std::vector<Key> &processes, const std::string &name) const;  // asks before the desktop itself ends
  void end_chosen();
  void end_by_force(const std::string &name, const std::vector<Key> &processes, bool ask);
  void send(const std::vector<Key> &processes, int signal);
  void lower(const std::vector<Key> &processes);
  void look_at_ending();
  void start_program();
  void chosen_changed();

  Page page_ = Page::Processes;
  Order order_, details_order_;
  int every_ = 1000;  // milliseconds; 0: stopped
  bool each_ = false, above_ = false;

  std::shared_ptr<Sampler> sampler_ = std::make_shared<Sampler>();
  std::shared_ptr<Snapshot> last_;
  Now now_;
  std::vector<Group> groups_;  // point into now_
  std::set<std::pair<pid_t, std::uint64_t>> open_;
  std::optional<Ending> ending_;
  Windows windows_;
  nde::Apps apps_;
  N_Task task_, hardware_task_;
  bool reading_ = false;

  nde::SideList *side_ = nullptr;
  N_Input *search_ = nullptr;
  N_Button *start_ = nullptr, *end_ = nullptr, *more_ = nullptr;
  Table *processes_ = nullptr, *details_ = nullptr;
  Performance *performance_ = nullptr;
  N_Box *stuck_ = nullptr;  // tells about what doesn't end
  N_Button *force_ = nullptr, *leave_ = nullptr;
  nde::SettingsClient settings_;
};

}  // namespace nexo
