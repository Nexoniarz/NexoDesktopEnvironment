// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "picture_chooser.hpp"

#include <NTK/N_File_Chooser.H>

#include <filesystem>
#include <system_error>

#include "i18n.hpp"

namespace nde {

std::string choose_picture(const std::string &current) {
  // TRANSLATORS: the kinds of files in a file chooser; keep what is in the brackets
  const char *file = n_file_chooser(_("Picture as the background"),
                                    _("Pictures (*.{png,jpg,jpeg,gif,bmp,svg})"),
                                    current.empty() ? nullptr : current.c_str());
  if (!file) return {};
  std::error_code error;
  const std::filesystem::path path = std::filesystem::absolute(file, error);
  return error ? std::string() : path.string();
}

}  // namespace nde
