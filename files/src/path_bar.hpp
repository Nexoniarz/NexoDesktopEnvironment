// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Where one is: a key for each folder on the way, or a field to type it.
#pragma once

#include <NTK/N_Group.H>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "drop_places.hpp"

class N_Input;

namespace nexo {

class PathBar : public N_Group {
 public:
  PathBar(int x, int y, int w, int h, std::function<void(const std::filesystem::path &)> chosen);

  // Files that are dragged onto one of the folders.
  void on_drop(std::function<void(const std::filesystem::path &folder, const std::vector<std::filesystem::path> &files)> drop);

  void show_folder(const std::filesystem::path &folder);
  void show_name(const std::string &name);  // of what isn't a folder, such as the trash
  void edit(const std::string &typed = {});  // from this on; empty: the folder it shows
  void stop_editing();

  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;

 protected:
  void draw() override;

 private:
  void fill();
  int step_under_mouse() const;  // -1: none

  std::function<void(const std::filesystem::path &)> chosen_;
  std::filesystem::path folder_;
  std::string name_;
  std::vector<std::filesystem::path> steps_;  // of the keys, one after the other
  nde::DropPlaces drops_;
  N_Input *field_ = nullptr;
};

}  // namespace nexo
