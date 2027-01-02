// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Folders with pictures to look through, shown as the file manager shows files:
// with its view, its way to the folder, its places and its options.
#pragma once

#include <NTK/N_Group.H>
#include <NTK/N_Task.H>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "drives.hpp"
#include "file_view.hpp"
#include "mime.hpp"
#include "options.hpp"

class N_Box;
class N_Button;

namespace nde {
class Menu;
class SideList;
}

namespace nexo {

class PathBar;

class Gallery : public N_Group {
 public:
  struct Host {
    std::function<void(const std::filesystem::path &)> open;               // one picture, with those beside it
    std::function<void(std::vector<std::filesystem::path>)> open_only;     // several that were selected
    std::function<void(nde::Menu &, const std::filesystem::path &)> add_open_with;
    std::function<void(const std::filesystem::path &)> edit;               // empty if there is no program for that
    std::function<void(const std::filesystem::path &)> show_in_files;      // in the file manager
    std::function<void(const std::filesystem::path &)> as_background;      // empty if that can't be done
    std::function<void()> went;                                            // to another folder
  };
  Gallery(const nde::MimeTypes &types, Host host);
  ~Gallery() override;

  void visit(const std::filesystem::path &folder, const std::filesystem::path &select = {});
  void visit_first();  // the folder with the user's pictures, or home
  const std::filesystem::path &folder() const { return folder_; }
  void use();  // gives it the keyboard
  bool press_key();  // one that the view had no use for

  void resize(int x, int y, int w, int h) override;

 private:
  struct SidePlace {
    std::filesystem::path folder;
    std::string drive{};  // to mount first
  };
  N_Button *add_key(const char *icon, const char *name, std::function<void()> press);
  void fill_places();
  void go(const std::filesystem::path &folder);  // and remembers the way back
  void go_side(int index);
  void go_typed(const std::filesystem::path &path);
  void back();
  void up();
  void load();
  void loaded(Listing listing);
  void open_selected();
  void open_menu(int x, int y);
  void rename(const Item &item, const std::string &name);
  void trash_selected();
  void dropped(const std::vector<std::filesystem::path> &files);
  void zoom(int by);
  void tell();
  static void on_look(void *self);  // whether the folder has changed

  const nde::MimeTypes &types_;
  Host host_;
  Options options_;  // those of the file manager
  std::filesystem::path home_, folder_;
  std::vector<std::filesystem::path> back_;
  std::filesystem::file_time_type time_{};
  FileView::Paths select_next_;
  std::vector<SidePlace> side_places_;
  N_Task task_;
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);  // for answers that come later
  nde::SideList *side_ = nullptr;
  N_Button *back_key_, *up_key_, *files_key_;
  PathBar *path_;
  FileView *view_;
  N_Box *status_;
  nde::Drives drives_;  // last: it calls us
};

}  // namespace nexo
