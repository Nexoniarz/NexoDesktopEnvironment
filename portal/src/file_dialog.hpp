// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// A window of the file manager for opening or saving files, for another program.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ask_for_files.hpp"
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
  Message answer_with(const FileAnswer &answer) const;

  const Request request_;
  const Message message_;
  std::optional<FileAnswer> answer_;
  bool worked_ = true;
  std::unique_ptr<Command> window_;  // last: it calls us
};

}  // namespace nde
