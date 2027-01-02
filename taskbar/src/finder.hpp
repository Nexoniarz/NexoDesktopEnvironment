// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the search on the start screen finds besides the programs that are here:
// files of the user, and programs that Flatpak could install.
#pragma once

#include <NTK/N_Task.H>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "command.hpp"
#include "flatpak.hpp"

namespace nde {

struct FoundFile {
  std::filesystem::path path;
  bool folder = false;
  std::string type;
  std::vector<std::string> icons;  // names for its picture, best first
};

// The names that have `wanted` (as plain() writes it) in them, best first. Hidden folders
// are left out, and so is what is too deep or takes too long. Ends soon once `stop` is set.
std::vector<FoundFile> find_files(const std::filesystem::path &home, const std::string &wanted, const std::atomic<bool> &stop);

class Finder {
 public:
  explicit Finder(std::function<void()> changed) : changed_(std::move(changed)) {}
  ~Finder();
  Finder(const Finder &) = delete;
  Finder &operator=(const Finder &) = delete;

  // A moment after the last letter. An empty text forgets everything.
  void look(const std::string &text, bool files, bool store);

  const std::vector<FoundFile> &files() const { return files_; }
  const std::vector<StoreProgram> &store() const { return store_; }
  bool busy() const { return looking_ || asking_; }

 private:
  void cancel();
  void start();
  static void on_pause(void *self);

  std::function<void()> changed_;
  std::string text_;
  bool want_files_ = false, want_store_ = false;
  bool looking_ = false, asking_ = false;
  std::vector<FoundFile> files_;
  std::vector<StoreProgram> store_;
  std::shared_ptr<std::atomic<bool>> stop_;
  N_Task task_;
  std::unique_ptr<Command> command_;
};

}  // namespace nde
