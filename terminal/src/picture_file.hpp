// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <string>

#include "vt/images.hpp"

namespace nexo {

// A picture for behind the letters, of any kind that NTK reads; nullptr if it can't.
vt::ImagePtr read_picture(const std::string &file);

}  // namespace nexo
