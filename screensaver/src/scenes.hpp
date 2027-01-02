// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The scenes of the screensaver. Each is a picture for a moment, in any size, so that
// the settings can show a small one.
#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace nde {

class Scene {
 public:
  Scene() = default;
  virtual ~Scene() = default;
  Scene(const Scene &) = delete;
  Scene &operator=(const Scene &) = delete;

  // Outside of drawing: here files are read.
  virtual void prepare(double /*seconds*/, int /*w*/, int /*h*/) {}
  virtual void draw(double seconds, int x, int y, int w, int h) = 0;
  virtual double pause() const { return 1.0 / 30; }  // seconds until the next picture
};

// `pictures` is the folder for "pictures"; empty: the user's own.
std::unique_ptr<Scene> make_scene(const std::string &id, const std::filesystem::path &pictures);
std::string scene_label(const std::string &id);  // for people

}  // namespace nde
