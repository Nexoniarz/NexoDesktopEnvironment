// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window with one picture, and the way to the others in its folder.
#pragma once

#include <NTK/N_Double_Window.H>
#include <NTK/N_Task.H>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps.hpp"
#include "command.hpp"
#include "mime.hpp"
#include "picture.hpp"
#include "settings_client.hpp"
#include "view.hpp"

class N_Box;
class N_Button;

namespace nde {
class Menu;
}

namespace nexo {

class Gallery;

class ViewerWindow : public N_Double_Window {
 public:
  explicit ViewerWindow(const nde::MimeTypes &types);
  ~ViewerWindow() override;

  void open(const std::filesystem::path &file);  // or a folder; empty: that of the user's pictures
  void only(std::vector<std::filesystem::path> files);  // these, wherever they are

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  class Canvas;

  std::vector<std::filesystem::path> all() const;
  void show_gallery();  // with the folder of the picture
  void show_picture();  // and not the gallery
  bool in_gallery() const;
  void show_file(const std::filesystem::path &file);
  void read();
  void move_on();
  static void on_next(void *self);
  void step(int by);
  void turn(int quarters);
  void zoom(double factor);
  void toggle_full();
  void to_trash();
  void as_background(const std::filesystem::path &file);
  void show_in_files(const std::filesystem::path &file);
  void ask_for_file();
  void add_open_with(nde::Menu &menu, const std::filesystem::path &file);
  void edit(const std::filesystem::path &file);
  void open_menu(int x, int y);
  bool press_key();
  void place();
  void tell();  // the title, and what the bar says
  N_Button *add_key(const char *icon, const std::string &name, std::function<void()> run);

  std::filesystem::path file_;
  std::vector<std::filesystem::path> chosen_;
  std::shared_ptr<Picture> picture_;
  View view_;
  int quarters_ = 0;
  bool reading_ = false;
  N_Task task_;
  Canvas *canvas_ = nullptr;
  Gallery *gallery_ = nullptr;
  bool from_gallery_ = false;  // Escape goes back there
  std::unique_ptr<nde::Command> file_window_;
  N_Box *text_ = nullptr;
  N_Button *size_ = nullptr;
  std::vector<N_Button *> left_, right_;  // the keys on the bar
  const nde::MimeTypes &types_;
  nde::Apps apps_;
  nde::SettingsClient settings_;
};

}  // namespace nexo
