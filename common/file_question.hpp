// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Asking the user for files. The file manager does it, in a window of a process
// of its own: here is what it is told on its command line, and what it answers.
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

struct FileQuestion {
  enum class Kind { Open, Folder, Save };
  struct Filter {
    std::string name;
    std::vector<std::string> rules;  // "*.png", or a type: "type:image/png", "type:image/*"; none: all files
  };

  Kind kind = Kind::Open;
  bool several = false;
  std::string title, accept;    // of the window, and of the key that takes the files; may be empty
  std::string name;             // to save as
  std::vector<Filter> filters;
  std::size_t filter = 0;       // the one it begins with
  std::filesystem::path where;  // a folder, or a file in it; empty: where the last one was taken
  unsigned long parent = 0;     // the window that it belongs to; 0 for none
};

struct FileAnswer {
  std::vector<std::filesystem::path> files;  // none if the user didn't want to
  std::size_t filter = 0;
};

// Whether a file is to be shown, by its name and its type.
bool fits(const FileQuestion::Filter &filter, std::string_view name, std::string_view type);

// The options for nexo-files, and what they mean there.
std::vector<std::string> options_of(const FileQuestion &question);
// False if it isn't one of them, or a wrong one. "--choose=…" comes first.
bool read_option(std::optional<FileQuestion> &question, const std::string &option);

std::string answer_text(const FileAnswer &answer);
FileAnswer read_answer(const std::string &text);

}  // namespace nde
