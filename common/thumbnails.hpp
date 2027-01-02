// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Little pictures of picture files, made on another thread, one after the other.
#pragma once

#include <NTK/N_RGB_Image.H>
#include <NTK/N_Task.H>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include <cstdint>
#include <filesystem>

namespace nde {

struct PictureFile {
  std::filesystem::path path;
  std::string type;  // image/png or image/jpeg; others only with a Reader
  std::uint64_t size = 0;
  std::int64_t time = 0;  // of the last change
};

class Thumbnails {
 public:
  explicit Thumbnails(std::function<void()> changed) : changed_(std::move(changed)) {}
  ~Thumbnails() { task_.cancel(); }
  Thumbnails(const Thumbnails &) = delete;
  Thumbnails &operator=(const Thumbnails &) = delete;

  // For more kinds of pictures. `read` is called on another thread, and gives nullptr if it can't.
  struct Reader {
    bool (*knows)(const std::filesystem::path &file);
    std::unique_ptr<N_RGB_Image> (*read)(const std::filesystem::path &file);
  };
  static void read_with(Reader reader);  // for all of them; before the first is made

  // nullptr when it has none, or not yet: `changed` tells when there are more.
  N_RGB_Image *of(const PictureFile &item, std::uint64_t biggest_file);
  void room(int width, int height);  // for the largest ones
  void forget_waiting();  // another folder is shown

 private:
  struct Thumbnail {
    std::int64_t time = 0;
    std::uint64_t size = 0;
    std::shared_ptr<N_RGB_Image> picture;  // nullptr: being made, or it can't be
  };
  void next();

  int width_ = 92, height_ = 60;
  std::function<void()> changed_;
  std::map<std::string, Thumbnail> known_;
  std::deque<PictureFile> waiting_;
  bool working_ = false;
  N_Task task_;
};

}  // namespace nde
