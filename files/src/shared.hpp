// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What all windows of the program have together.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "addresses.hpp"
#include "apps.hpp"
#include "clipboard.hpp"
#include "drives.hpp"
#include "file_question.hpp"
#include "history.hpp"
#include "mime.hpp"
#include "options.hpp"
#include "settings_client.hpp"

namespace nexo {

class FilesWindow;
class Preferences;

// Where one can be.
struct Place {
  std::filesystem::path folder;
  bool trash = false;   // then the folder is empty
  std::string network{};  // the same: "network:///", or a server whose shares are shown
  bool computer = false;  // the same: all disks
  bool is_folder() const { return !trash && network.empty() && !computer; }
  bool operator==(const Place &) const = default;
};

// For people who type, and for keeping it: a path, "trash:///", "computer:///"
// or a server; empty if the text is none of them.
std::string address_of(const Place &place);
std::optional<Place> place_at(const std::string &address);

class Shared {
 public:
  Shared();
  ~Shared();
  Shared(const Shared &) = delete;
  Shared &operator=(const Shared &) = delete;

  void open_window(const Place &place, const std::filesystem::path &select = {},
                   const std::string &address = {});
  void open_tabs(const std::vector<Place> &places);  // in the window that was used last
  void open_kept_tabs();  // of the last time
  void keep_tabs(const std::vector<Place> &places, std::size_t at) const;
  void used(FilesWindow *window) { last_ = window; }
  void close_window(FilesWindow *window);  // later, as it may be its own callback
  void options_changed();  // keeps them, and all windows follow
  void show_preferences();
  Look look_of(const Place &place) const;
  void set_look(const Place &place, const Look &look);
  void leave(const std::filesystem::path &root);  // no window is to be in the way of a drive that goes
  std::vector<std::filesystem::path> trashes() const;  // on all disks

  nde::Apps &fresh_apps();  // programs come and go

  nde::MimeTypes types;
  FileClipboard clipboard;
  Options options;
  std::vector<NetworkDrive> network_drives;
  std::filesystem::path home, data_home, bookmarks_file;
  History history;

  // While another program waits for files: what it wants, and what it gets.
  std::optional<nde::FileQuestion> question;
  nde::FileAnswer answer;
  std::filesystem::path folder_to_choose_in() const;
  void keep_chosen_folder(const std::filesystem::path &folder) const;

  bool save_network_drives();  // and shows them everywhere
  void changed();  // the places at the left

 private:
  nde::Apps apps_;
  Looks looks_;
  FilesWindow *last_ = nullptr;
  std::unique_ptr<Preferences> preferences_;
  std::vector<std::unique_ptr<FilesWindow>> windows_, closed_;

 public:
  nde::Drives drives;  // last: these call the windows
  nde::SettingsClient settings;
};

}  // namespace nexo
