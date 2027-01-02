// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "thumbnails.hpp"

#include <NTK/N_JPEG_Image.H>
#include <NTK/N_PNG_Image.H>

#include <algorithm>
#include <optional>
#include <utility>

namespace nde {

namespace {

constexpr std::size_t kMostKnown = 2000;

std::optional<Thumbnails::Reader> &reader() {
  static std::optional<Thumbnails::Reader> it;
  return it;
}

bool is_known(const PictureFile &item) {
  return reader() ? reader()->knows(item.path) : item.type == "image/png" || item.type == "image/jpeg";
}

std::shared_ptr<N_RGB_Image> make(const PictureFile &item, int most_width, int most_height) {
  std::unique_ptr<N_RGB_Image> whole;
  if (reader()) whole = reader()->read(item.path);
  else if (item.type == "image/png") whole = std::make_unique<N_PNG_Image>(item.path.c_str());
  else whole = std::make_unique<N_JPEG_Image>(item.path.c_str());
  if (!whole || whole->fail() || whole->w() <= 0 || whole->h() <= 0) return nullptr;
  const double scale = std::min({static_cast<double>(most_width) / whole->w(),
                                 static_cast<double>(most_height) / whole->h(), 1.0});
  const int width = std::max(static_cast<int>(whole->w() * scale), 1);
  const int height = std::max(static_cast<int>(whole->h() * scale), 1);
  // By halves, as each step looks only at the nearest points.
  std::unique_ptr<N_Image> small = std::move(whole);
  while (small->w() > 2 * width && small->h() > 2 * height)
    small.reset(small->copy(small->w() / 2, small->h() / 2));
  if (small->w() != width || small->h() != height) small.reset(small->copy(width, height));
  if (!dynamic_cast<N_RGB_Image *>(small.get())) return nullptr;
  return std::shared_ptr<N_RGB_Image>(static_cast<N_RGB_Image *>(small.release()));
}

}  // namespace

void Thumbnails::read_with(Reader wanted) { reader() = wanted; }

void Thumbnails::room(int width, int height) {
  if (width == width_ && height == height_) return;
  width_ = width;
  height_ = height;
  task_.cancel();
  working_ = false;
  waiting_.clear();
  known_.clear();
}

N_RGB_Image *Thumbnails::of(const PictureFile &item, std::uint64_t biggest_file) {
  if (!is_known(item) || item.size == 0 || item.size > biggest_file)
    return nullptr;
  const auto it = known_.find(item.path.string());
  if (it != known_.end() && it->second.time == item.time && it->second.size == item.size) return it->second.picture.get();
  if (known_.size() >= kMostKnown) known_.clear();
  known_[item.path.string()] = {item.time, item.size, nullptr};
  waiting_.push_back(item);
  next();
  return nullptr;
}

void Thumbnails::forget_waiting() {
  for (const PictureFile &item : waiting_) known_.erase(item.path.string());  // to be asked for again
  waiting_.clear();
}

void Thumbnails::next() {
  if (working_ || waiting_.empty()) return;
  working_ = true;
  PictureFile item = std::move(waiting_.front());
  waiting_.pop_front();
  const std::string path = item.path.string();
  task_ = N_Task::run([item = std::move(item), width = width_, height = height_] { return make(item, width, height); },
                      [this, path](std::shared_ptr<N_RGB_Image> picture) {
                        working_ = false;
                        if (const auto it = known_.find(path); it != known_.end() && picture) {
                          it->second.picture = std::move(picture);
                          changed_();
                        }
                        next();
                      });
}

}  // namespace nde
