// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "finder.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <utility>

#include "apps.hpp"
#include "mime.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr double kPause = 0.3;         // seconds without a letter
constexpr double kPatience = 30;       // for Flatpak, which may have to fetch its list first
constexpr std::size_t kShortest = 2;   // letters; of one there would be thousands
constexpr std::size_t kMostFiles = 24, kMostPrograms = 12;
constexpr std::chrono::seconds kLongest{4};
constexpr int kDeepest = 12;

// How well a name fits: 0 is best.
int distance(const std::string &name, const std::string &wanted) {
  const std::size_t at = name.find(wanted);
  if (at == std::string::npos) return -1;
  if (at == 0) return name.size() == wanted.size() || name[wanted.size()] == '.' ? 0 : 1;
  const char before = name[at - 1];
  return before == ' ' || before == '-' || before == '_' || before == '.' || before == '(' ? 2 : 3;
}

}  // namespace

std::vector<FoundFile> find_files(const std::filesystem::path &home, const std::string &wanted, const std::atomic<bool> &stop) {
  struct Folder {
    std::filesystem::path path;
    int deep = 0;
  };
  struct Hit {
    int distance = 0, deep = 0;
    std::filesystem::path path;
    bool folder = false;
    bool operator<(const Hit &other) const { return std::tie(distance, deep, path) < std::tie(other.distance, other.deep, other.path); }
  };
  std::vector<Hit> hits;
  if (wanted.empty()) return {};
  const auto end = std::chrono::steady_clock::now() + kLongest;
  // The nearest first: when time is up, those are what people mean.
  for (std::deque<Folder> waiting{{home, 0}}; !waiting.empty() && !stop; waiting.pop_front()) {
    if (std::chrono::steady_clock::now() > end) break;
    const Folder &now = waiting.front();
    std::vector<Folder> inside;
    std::error_code error;
    for (std::filesystem::directory_iterator it(now.path, std::filesystem::directory_options::skip_permission_denied, error), none;
         !error && it != none && !stop; it.increment(error)) {
      const std::string name = it->path().filename().string();
      if (name.empty() || name[0] == '.') continue;
      std::error_code unknown;
      const bool link = it->is_symlink(unknown);
      const bool folder = it->is_directory(unknown);
      if (const int far = distance(plain(name), wanted); far >= 0) {
        hits.push_back({far, now.deep, it->path(), folder});
        // The worst ones go from time to time, or a folder with a million names would fill the memory.
        if (hits.size() >= 50 * kMostFiles) {
          std::ranges::nth_element(hits, hits.begin() + kMostFiles, std::less{});
          hits.resize(kMostFiles);
        }
      }
      if (folder && !link && now.deep < kDeepest) inside.push_back({it->path(), now.deep + 1});
    }
    std::ranges::move(inside, std::back_inserter(waiting));
  }
  if (stop) return {};
  std::ranges::sort(hits, std::less{});
  if (hits.size() > kMostFiles) hits.resize(kMostFiles);
  MimeTypes mime;
  if (!hits.empty()) mime.load(data_folders());
  std::vector<FoundFile> out;
  for (Hit &hit : hits) {
    FoundFile file{.path = std::move(hit.path), .folder = hit.folder, .type = {}, .icons = {}};
    file.type = file.folder ? "inode/directory" : mime.type_by_name(file.path);
    file.icons = mime.icons_of(file.type);
    out.push_back(std::move(file));
  }
  return out;
}

Finder::~Finder() { cancel(); }

void Finder::cancel() {
  Ntk::remove_timeout(on_pause, this);
  if (stop_) *stop_ = true;
  task_.cancel();
  command_.reset();
  looking_ = asking_ = false;
}

void Finder::look(const std::string &text, bool files, bool store) {
  if (text == text_) return;
  cancel();
  text_ = text;
  files_.clear();
  store_.clear();
  want_files_ = files;
  want_store_ = store;
  if (plain(text).size() < kShortest) return;
  looking_ = files;
  asking_ = store;
  Ntk::add_timeout(kPause, on_pause, this);
}

void Finder::on_pause(void *self) { static_cast<Finder *>(self)->start(); }

void Finder::start() {
  if (const char *home = std::getenv("HOME"); want_files_ && home && home[0] == '/') {
    stop_ = std::make_shared<std::atomic<bool>>(false);
    task_ = N_Task::run([home = std::filesystem::path(home), wanted = plain(text_), stop = stop_] { return find_files(home, wanted, *stop); },
                        [this](std::vector<FoundFile> found) {
                          looking_ = false;
                          files_ = std::move(found);
                          changed_();
                        });
  } else {
    looking_ = false;
  }
  if (!want_store_) return;
  command_ = std::make_unique<Command>(
      flatpak_search(text_), nullptr,
      [this](const Command::Result &result) {
        const auto old = std::move(command_);
        asking_ = false;
        store_ = read_store(result.output);
        if (store_.size() > kMostPrograms) store_.resize(kMostPrograms);
        changed_();
      },
      kPatience);
}

}  // namespace nde
