// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Running AppImages, and putting them among the programs.
#include <NTK/n_ask.H>
#include <stdlib.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "appimage.hpp"
#include "command.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "lines.hpp"
#include "run_app.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr const char *kUnpacker = "unsquashfs";
constexpr double kPatience = 60;  // seconds, for large ones on slow disks

fs::path icon_folder() { return data_folders().front() / "icons" / "nexo-appimages"; }

// Programs take a picture's kind from its name, and ".DirIcon" says nothing.
std::string ending_of(const fs::path &picture) {
  std::string start(1, '\0');
  std::ifstream(picture, std::ios::binary).read(start.data(), 1);
  return start == "<" ? ".svg" : ".png";
}

void remove_icons(const fs::path &file) {
  std::error_code error;
  const std::string name = entry_of_appimage(file).stem().string();
  for (const char *ending : {".svg", ".png"}) fs::remove(icon_folder() / (name + ending), error);
}

void write_entry(const fs::path &file, const Unpacked &inside) {
  const fs::path entry = entry_of_appimage(file);
  std::error_code error;
  fs::path icon;
  if (!inside.icon.empty()) {
    icon = icon_folder() / (entry.stem().string() + ending_of(inside.icon));
    fs::create_directories(icon.parent_path(), error);
    if (!error) fs::copy_file(inside.icon, icon, fs::copy_options::overwrite_existing, error);
    if (error) icon.clear();  // then without it
    error.clear();
  }
  const auto text = appimage_entry(file, inside.app, icon);
  fs::create_directories(entry.parent_path(), error);
  if (!text || error || !write_file(entry, *text))
    n_alert(_("%s can't be put among the programs."), printable(file.filename().string()).c_str());
}

// Reads what is inside without running any of it.
class Keeper {
 public:
  Keeper(fs::path file, std::uint64_t at, fs::path folder) : file_(std::move(file)), folder_(std::move(folder)) {
    command_ = std::make_unique<Command>(
        std::vector<std::string>{kUnpacker, "-no-progress", "-no-xattrs", "-offset", std::to_string(at), "-dest", (folder_ / "inside").string(),
                                 file_.string(), "*.desktop", ".DirIcon", "*.png", "*.svg", "usr/share/icons"},
        nullptr,
        [this](const Command::Result &) {  // also when it has complained: some of it may be there
          write_entry(file_, look_into(folder_ / "inside", AppContext::from_environment()));
          done_ = true;
        },
        kPatience);
  }
  ~Keeper() {
    command_.reset();
    std::error_code error;
    fs::remove_all(folder_, error);
  }
  Keeper(const Keeper &) = delete;
  Keeper &operator=(const Keeper &) = delete;
  bool done() const { return done_; }

 private:
  fs::path file_, folder_;
  std::unique_ptr<Command> command_;
  bool done_ = false;
};

}  // namespace

void run_appimage(const fs::path &file) {
  const std::string name = printable(file.filename().string());
  if (!may_run(file)) {
    const std::string question = format(_("%s is a program. Run it, now and from now on?"), name);
    if (n_choice("%s\n%s", _("Cancel"), _("Run"), nullptr, question.c_str(),
                 _("It can do all that you can do. Only run programs from places you trust.")) != 1)
      return;
    if (!allow_to_run(file)) return n_alert(_("That didn't work with %s: %s"), name.c_str(), std::strerror(errno));
  }
  if (const int error = launch(appimage_command(file), file.parent_path().string()))
    n_alert(_("%s could not be started: %s"), name.c_str(), std::strerror(error));
}

bool is_kept_appimage(const fs::path &file) {
  std::error_code error;
  return fs::exists(entry_of_appimage(file), error);
}

void keep_appimage(const fs::path &file, bool keep) {
  static std::vector<std::unique_ptr<Keeper>> keepers;
  std::erase_if(keepers, [](const auto &keeper) { return keeper->done(); });
  std::error_code error;
  if (!keep) {
    remove_icons(file);
    if (!fs::remove(entry_of_appimage(file), error)) n_alert(_("That didn't work with %s: %s"), printable(file.filename().string()).c_str(), error.message().c_str());
    return;
  }
  const auto at = packed_folder(file);
  std::string folder = (fs::temp_directory_path(error) / "nexo-appimage-XXXXXX").string();
  if (at && !error && has_program(kUnpacker) && mkdtemp(folder.data())) {
    keepers.push_back(std::make_unique<Keeper>(file, *at, folder));
    return;
  }
  write_entry(file, {});
}

}  // namespace nde
