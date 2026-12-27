// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A window of the file manager: places on the left, a folder on the right.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_Task.H>

#include <memory>
#include <string>
#include <vector>

#include "connection.hpp"
#include "file_view.hpp"
#include "jobs.hpp"
#include "shared.hpp"

class N_Box;
class N_Button;
class N_Progress;
class N_Search_Input;

namespace nde {
class Menu;
class SideList;
}  // namespace nde

namespace nexo {

class PathBar;

class FilesWindow : public N_Double_Window {
 public:
  FilesWindow(Shared &shared, const Place &place, const std::filesystem::path &select);
  ~FilesWindow() override;

  void places_changed();  // a drive came or went, or a bookmark

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

  void go_to(const std::filesystem::path &path);  // of something typed: a file is shown in its folder

 private:
  struct SidePlace {
    Place place;
    std::string drive{};    // to mount first
    std::string address{};  // to connect first
    enum class Kind { Fixed, Bookmark, Drive, Network, AddNetwork } kind = Kind::Fixed;
  };
  void arrange();
  void fill_places();
  void choose_place();  // the one at the left where we are
  N_Button *add_key(const char *icon, const char *name, std::function<void()> press);

  void go(const Place &place);           // and remembers the way back
  void go_side(int index);
  void side_menu(int index, int x, int y);
  void open_address(const std::string &address, const std::string &name);
  void connect(const std::string &address, const std::string &name, std::function<void()> then = {});
  void add_network_drive();
  void leave_drive(const std::filesystem::path &root, std::function<void()> then);
  void unmount(const std::string &id, const std::filesystem::path &root);
  void disconnect_drive(const std::filesystem::path &root);
  void list_servers();
  void show_title();
  std::string name_of_side(const std::string &address) const;
  void step(std::vector<Place> &from, std::vector<Place> &to);
  void go_up();
  void visit(const Place &place);
  void load();
  void show_items();
  void show_status();
  void look();  // whether the folder has changed

  void open_selected();
  void open_with(const std::vector<Item> &items, const std::string &id);
  void show_menu(int x, int y);
  void show_main_menu();
  void add_open_with(nde::Menu &menu, const std::vector<Item> &items);
  void add_view_choices(nde::Menu &menu);
  void add_folder_choices(nde::Menu &menu);
  void add_item_choices(nde::Menu &menu, const std::vector<Item> &items);
  void sort_by(Sort by);
  void set_list(bool on);
  void set_hidden(bool on);

  void copy(bool cut);
  void paste();
  void transfer(Work::Kind kind, std::vector<std::filesystem::path> files, const std::filesystem::path &folder);
  void dropped(const std::vector<std::filesystem::path> &files, const std::filesystem::path &folder);
  void make_folder();
  void make_file();
  void rename(const Item &item, const std::string &name);
  void rename_selected();
  void trash_selected();
  void delete_selected();
  void empty_trash();
  void work_on(Work::Kind kind, const std::vector<Item> &items);
  void finished(const Work &work, const Outcome &outcome);
  void report(const Work &work, const Outcome &outcome);
  void open_terminal(const std::filesystem::path &folder);
  void set_bookmark(const std::filesystem::path &folder, bool on);
  bool is_bookmark(const std::filesystem::path &folder) const;
  void close();
  bool shortcut();

  static void on_look(void *self);
  static void on_progress(void *self);

  Shared &shared_;
  Place place_;
  std::vector<Place> back_, forward_;
  std::vector<Item> all_;  // before the filter
  int error_ = 0;
  FileView::Paths select_next_;
  std::filesystem::path name_next_;
  std::filesystem::file_time_type time_{};
  N_Task loading_;
  std::uint64_t free_ = 0;
  bool tried_ = false;  // to connect the server that is shown
  std::string trouble_;   // why the network can't be shown
  std::string busy_with_;  // the drive we are connecting
  std::unique_ptr<Connection> connection_;
  std::unique_ptr<Command> listing_, leaving_;
  Sort sort_ = Sort::Name;
  std::vector<SidePlace> side_places_;
  bool jobs_shown_ = false;
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);  // for answers that come later

  nde::SideList *side_;
  N_Button *back_key_, *forward_key_, *up_key_, *look_key_, *menu_key_, *stop_key_;
  PathBar *path_;
  N_Search_Input *filter_;
  FileView *view_;
  N_Box *status_, *job_text_;
  N_Progress *job_bar_;
  Jobs jobs_;  // last: it calls the others
};

}  // namespace nexo
