// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A window of the file manager: places on the left, on the right tabs with a
// folder, or two of them side by side.
#pragma once

#include <NTK/N_Double_Window.H>

#include <memory>
#include <string>
#include <vector>

#include "connection.hpp"
#include "jobs.hpp"
#include "pane.hpp"

class N_Box;
class N_Button;
class N_Progress;
class N_Search_Input;

namespace nde {
class Menu;
class SideList;
class Tabs;
}  // namespace nde

namespace nexo {

class ChooseBar;
class PathBar;

class FilesWindow : public N_Double_Window {
 public:
  FilesWindow(Shared &shared, const Place &place, const std::filesystem::path &select);
  ~FilesWindow() override;

  void places_changed();  // a drive came or went, or a bookmark
  void options_changed();
  void open_tab(const Place &place);
  void choose_tab(std::size_t index);
  void leave(const std::filesystem::path &root);
  std::vector<Place> places() const;  // of its tabs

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

  // Tabs, and the folders in them.
  Tab &tab() const { return *tabs_.at(tab_); }
  Pane &here() const { return tab().here(); }  // the one the user works with
  std::unique_ptr<Pane> make_pane();
  void use(const Pane &pane);
  void show_here();  // around the view: where it is, and what one can do
  void show_tabs();
  std::string name_of_side(const std::string &address) const;
  void step_tab(int by);
  void close_tab(std::size_t index);
  void reopen_tab();
  void remove_pane(std::unique_ptr<Pane> pane);
  void split();  // or one again
  void other_side();
  std::string title_of_tab(const Place &place) const;
  void tell_title();
  void open_elsewhere(const Place &place);  // in another window, or a tab if there is to be only this one
  void each_pane(const std::function<void(Pane &)> &call) const;
  bool is_shown(const Pane &pane) const;
  void set_look(const Look &look);
  void zoom(int by);

  void go(const Place &place);           // and remembers the way back
  void go_side(int index);
  void side_menu(int index, int x, int y);
  void open_address(const std::string &address, const std::string &name);
  void open_disk(const std::string &id);
  void connect(const std::string &address, const std::string &name, std::function<void()> then = {});
  void add_network_drive();
  void unmount(const std::string &id, const std::filesystem::path &root);
  void disconnect_drive(const std::filesystem::path &root);
  void step(std::vector<Place> Pane::*from, std::vector<Place> Pane::*to);
  void go_up();
  bool can_go_up() const;
  void visit(Pane &pane, const Place &place);
  void load(Pane &pane);
  void list_servers(Pane &pane);
  void find_windows_computers(Pane &pane);
  void list_disks(Pane &pane);
  void loaded(Pane &pane, Listing listing);
  void show_items(Pane &pane);
  void show_status();
  void look();  // whether the folders have changed
  void filter_changed();
  void find_below(Pane &pane);

  void open_selected();
  void open_aside(const Item &item);
  void open_items_in_tabs();
  bool run_script(const Item &item);  // true if there is nothing more to do
  void run_program(const Item &item);
  void show_folder(const std::filesystem::path &folder);  // what there is to know about it
  void show_menu(int x, int y);
  void show_main_menu();
  void add_choice(nde::Menu &menu, Action action, const char *icon = nullptr);
  void add_open_with(nde::Menu &menu, const std::vector<Item> &items);
  void add_view_choices(nde::Menu &menu);
  void add_folder_choices(nde::Menu &menu);
  void add_item_choices(nde::Menu &menu, const std::vector<Item> &items);
  void add_disk_choices(nde::Menu &menu, const Item &item);
  void sort_by(Sort by);

  void copy(bool cut);
  void paste();
  Work work(Work::Kind kind, std::vector<std::filesystem::path> files, const std::filesystem::path &folder = {}) const;
  void start(Work work);
  void transfer(Work::Kind kind, std::vector<std::filesystem::path> files, const std::filesystem::path &folder);
  void dropped(std::vector<std::filesystem::path> files, const Place &place);  // asks what to do once the drag is over
  void take_dropped();
  void send_selected(Work::Kind kind);  // to a folder that is asked for
  void make_folder();
  void make_file();
  void made(const std::filesystem::path &file);
  void rename(const Item &item, const std::string &name);
  void rename_selected();
  void trash_selected();
  void delete_selected();
  void empty_trash();
  void undo();
  void redo();
  void work_on(Work::Kind kind, const std::vector<Item> &items);
  void finished(const Work &work, const Outcome &outcome);
  void report(const Work &work, const Outcome &outcome);
  void browse_pictures(const std::filesystem::path &folder);
  void open_terminal(const std::filesystem::path &folder);
  void set_bookmark(const std::filesystem::path &folder, bool on);
  bool is_bookmark(const std::filesystem::path &folder) const;
  void close();
  void run(Action action);
  bool shortcut();

  // While files are chosen for another program.
  void make_choose_bar();
  bool is_offered(const Item &item) const;
  std::vector<std::filesystem::path> chosen_files() const;
  void show_what_is_chosen();
  void take_name();  // of the file that is selected, to save as
  void accept();
  void accept_name();
  bool accept_typed(const std::filesystem::path &path);  // true if that was what is wanted
  void answer(std::vector<std::filesystem::path> files);

  static void on_look(void *self);
  static void on_dropped(void *self);
  static void on_progress(void *self);
  static void on_find(void *self);

  Shared &shared_;
  std::vector<std::unique_ptr<Tab>> tabs_;
  std::size_t tab_ = 0;
  std::vector<Place> closed_tabs_;
  std::vector<std::unique_ptr<Pane>> gone_;  // until nothing of them can be running
  std::string busy_with_;  // the drive we are connecting
  std::unique_ptr<Connection> connection_;
  std::unique_ptr<nde::Command> leaving_;
  std::unique_ptr<nde::Command> asking_;  // where to
  std::vector<std::filesystem::path> dropped_;
  Place dropped_on_;
  std::vector<SidePlace> side_places_;
  bool jobs_shown_ = false;
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);  // for answers that come later

  nde::SideList *side_;
  N_Button *back_key_, *forward_key_, *up_key_, *look_key_, *menu_key_, *stop_key_;
  PathBar *path_;
  N_Search_Input *filter_;
  nde::Tabs *tab_row_;
  N_Box *status_, *job_text_;
  N_Progress *job_bar_;
  ChooseBar *bar_ = nullptr;
  Jobs jobs_;  // last: it calls the others
};

// The key a menu shows beside a choice; how NTK writes them.
int menu_key(const Shortcuts &shortcuts, Action action);

}  // namespace nexo
