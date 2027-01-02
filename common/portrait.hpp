// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The pictures of users, as the login screen, the start screen and the
// settings show them.
#pragma once

#include <NTK/N_RGB_Image.H>

#include <filesystem>
#include <memory>
#include <string>

namespace nde {

// The picture of a user with this home folder, or the one that the system has for them; "" for none.
std::string picture_of(const std::filesystem::path &home, const std::string &user);

struct Self {
  std::string name, shown;  // to log in with, and for people
  std::filesystem::path home;
};
// Who runs this program. All empty if the system doesn't know them.
Self myself();

// "Anna Nowak,Room 1", as the system keeps it: only the name.
std::string real_name(const char *gecos, const std::string &user);

// A picture that fills a square with round corners, or the first letter of the name.
class Portrait {
 public:
  // `file` is a PNG or JPEG; "" for none. One that can't be shown is as good as none.
  Portrait(const std::string &shown, const std::string &file);
  explicit Portrait(std::unique_ptr<N_RGB_Image> image);
  void draw(int x, int y, int side) const;

 private:
  std::string letter_;
  std::unique_ptr<N_RGB_Image> image_;
  struct Made {
    int side = 0, radius = 0;
    N_Color ground = 0;
    bool operator==(const Made &) const = default;
  };
  mutable std::unique_ptr<N_RGB_Image> small_;  // as it was drawn last
  mutable Made made_;
};

}  // namespace nde
