// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window with the picture that was taken: to draw on it, cut it, copy and
// save it, and to take another one.
#pragma once

#include <NTK/N_Double_Window.H>

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "canvas.hpp"
#include "clipboard.hpp"
#include "command.hpp"
#include "grab.hpp"
#include "settings_client.hpp"
#include "tools.hpp"

class N_Box;

namespace nde {

enum class What { Screen, Monitor, Window, Part };

struct Wishes {
  bool at_once = false;  // the part that was drawn isn't changed any more
  bool edit = false;     // set when the user wants to draw on it
};
std::optional<Shot> shoot(What what, Wishes *wishes = nullptr);  // nullopt if there is nothing, or the user wanted nothing

class Editor : public N_Double_Window {
 public:
  // `file`: where it is from, or where it goes when it is saved; may be empty.
  Editor(Shot picture, std::filesystem::path file);
  ~Editor() override;

  bool busy() { return shown() || taking_; }
  bool has_clipboard() const { return clipboard_ && clipboard_->ours(); }

  void resize(int x, int y, int w, int h) override;
  int handle(int event) override;

 private:
  N_Button *add_key(const char *icon, const std::string &name, std::function<void()> run);
  void place();
  void tell();
  void choose_tool(Tool tool);
  void choose_pen(std::uint32_t rgb, std::size_t width);
  void choose_fill(bool filled);
  void choose_any_colour();
  void picture_menu();
  void ask_size();
  void ask_colours();
  void open();
  void open_file(const std::filesystem::path &file);
  void copy();
  bool save();
  void save_as();
  bool write(const std::filesystem::path &file);
  void take(What what);
  static void on_take(void *self);
  void take_menu();
  void more_menu();
  bool may_lose();  // what was drawn; asks if it is nowhere else
  void leave();
  bool press_key();
  void say(const std::string &text);

  Canvas *canvas_ = nullptr;
  std::array<ToolKey *, kTools> tools_{};
  std::array<ColourKey *, kColours.size()> colours_{};
  std::array<WidthKey *, kWidths.size()> widths_{};
  ColourKey *own_ = nullptr, *any_ = nullptr;  // the colour that isn't among them, and the key to choose one
  FillKey *fill_ = nullptr;
  N_Button *take_, *undo_, *redo_, *turn_, *picture_, *crop_, *copy_, *save_, *more_;
  N_Box *text_ = nullptr;
  std::uint32_t rgb_ = kColours[0];
  std::size_t width_ = 1;
  Tool tool_ = Tool::Select, before_ = Tool::Select;  // before_: the one to go back to after a colour was taken

  std::filesystem::path file_;
  std::uint64_t kept_ = 0;  // the state that was copied or saved
  std::string said_;        // of the last thing that was done
  int delay_ = 0;           // seconds
  What what_ = What::Screen;
  bool taking_ = false;
  std::unique_ptr<PictureClipboard> clipboard_;
  std::unique_ptr<Command> file_window_;
  SettingsClient settings_;
};

}  // namespace nde
