// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "icons.hpp"

#include <NTK/N_Icon.H>
#include <NTK/N_Shared_Image.H>

#include <map>
#include <memory>
#include <utility>

namespace nde {

N_Image *find_icon(const std::string &name, int size) {
  if (name.empty()) return nullptr;
  if (name[0] != '/') return N_Icon::get(name.c_str(), size);

  static std::map<std::pair<std::string, int>, std::unique_ptr<N_Image>> files;
  const auto [it, is_new] = files.try_emplace({name, size});
  if (is_new)
    if (N_Shared_Image *file = N_Shared_Image::get(name.c_str())) {
      // A copy, as each size has a scale of its own.
      if (file->w() > 0 && file->h() > 0) {
        it->second.reset(file->copy());
        it->second->scale(size, size, 1, 1);
      }
      file->release();
    }
  return it->second.get();
}

N_Image *generic_icon(int size) { return N_Icon::get("application-x-executable", size); }

}  // namespace nde
