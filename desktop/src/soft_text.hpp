// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Text on a picture of any colours: white, with a soft shadow around it.
#pragma once

#include <map>
#include <memory>
#include <string>

class N_RGB_Image;

namespace nde {

class SoftText {
 public:
  SoftText();
  ~SoftText();
  // One line, in the middle of the width, in the font in use.
  void draw(const std::string &text, int x, int y, int w, int h);
  void forget() { shadows_.clear(); }  // when other texts come

 private:
  static std::unique_ptr<N_RGB_Image> make_shadow(const std::string &text, int w, int h);

  std::map<std::string, std::unique_ptr<N_RGB_Image>> shadows_;
};

}  // namespace nde
