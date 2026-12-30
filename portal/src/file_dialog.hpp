// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// A window for opening or saving files, for another program.
#pragma once

#include <NTK/N_File_Chooser.H>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "request.hpp"

namespace nde {

class FileDialog {
 public:
  FileDialog(Request request, const MimeTypes &types, Message message);

  // Once the user is done: the answer. Until then nullptr.
  Message look();
  void close();  // the program no longer wants it
  const std::string &handle() const { return request_.handle; }

 private:
  void show();
  std::vector<std::filesystem::path> chosen() const;

  const Request request_;
  const Message message_;
  std::unique_ptr<N_File_Chooser> window_;
  bool closed_ = false;
};

}  // namespace nde
