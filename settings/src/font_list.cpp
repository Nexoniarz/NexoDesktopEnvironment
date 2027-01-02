// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "font_list.hpp"

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <memory>

namespace nexo {

namespace {

template <class T, void (*Free)(T *)> struct Freed {
  void operator()(T *it) const { Free(it); }
};

}  // namespace

std::vector<std::string> font_families(bool fixed) {
  std::vector<std::string> out;
  const std::unique_ptr<FcPattern, Freed<FcPattern, FcPatternDestroy>> pattern(FcPatternCreate());
  const std::unique_ptr<FcObjectSet, Freed<FcObjectSet, FcObjectSetDestroy>> what(FcObjectSetBuild(FC_FAMILY, FC_SPACING, FC_OUTLINE, nullptr));
  if (!pattern || !what) return out;
  FcPatternAddBool(pattern.get(), FC_OUTLINE, FcTrue);  // those of pixels have one size
  const std::unique_ptr<FcFontSet, Freed<FcFontSet, FcFontSetDestroy>> all(FcFontList(nullptr, pattern.get(), what.get()));
  for (int i = 0; all && i < all->nfont; ++i) {
    int spacing = FC_PROPORTIONAL;
    FcPatternGetInteger(all->fonts[i], FC_SPACING, 0, &spacing);  // most say nothing when they aren't fixed
    FcChar8 *family = nullptr;
    if ((fixed && spacing < FC_DUAL) || FcPatternGetString(all->fonts[i], FC_FAMILY, 0, &family) != FcResultMatch) continue;
    std::string name = reinterpret_cast<const char *>(family);
    // A comma is between families where themes name them, and a dot starts hidden ones.
    if (!name.empty() && name.front() != '.' && name.find(',') == std::string::npos) out.push_back(std::move(name));
  }
  std::ranges::sort(out);
  const auto same = std::ranges::unique(out);
  out.erase(same.begin(), same.end());
  return out;
}

}  // namespace nexo
