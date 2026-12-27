// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// What all windows of the program have together.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "apps.hpp"
#include "clipboard.hpp"
#include "drives.hpp"
#include "mime.hpp"
#include "settings_client.hpp"

namespace nexo {

class FilesWindow;

// Where one can be.
struct Place {
  std::filesystem::path folder;
  bool trash = false;  // then the folder is empty
  bool operator==(const Place &) const = default;
};

struct Options {
  bool list = false, hidden = false, backwards = false;
  std::string sort = "name";  // size, type, time
};

class Shared {
 public:
  Shared();
  ~Shared();
  Shared(const Shared &) = delete;
  Shared &operator=(const Shared &) = delete;

  void open_window(const Place &place, const std::filesystem::path &select = {});
  void close_window(FilesWindow *window);  // later, as it may be its own callback
  void save_options() const;

  nde::Apps &fresh_apps();  // programs come and go

  nde::MimeTypes types;
  FileClipboard clipboard;
  Options options;
  std::filesystem::path home, data_home, bookmarks_file;

 private:
  void changed();

  nde::Apps apps_;
  std::vector<std::unique_ptr<FilesWindow>> windows_, closed_;

 public:
  nde::Drives drives;  // last: these call the windows
  nde::SettingsClient settings;
};

}  // namespace nexo
