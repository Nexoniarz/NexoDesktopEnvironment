// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "ask_for_files.hpp"

#include <NTK/N_Window.H>
#include <NTK/platform.H>

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "i18n.hpp"

namespace nde {

std::unique_ptr<Command> ask_for_files(const FileQuestion &question, std::function<void(const FileAnswer &, bool worked)> done) {
  std::vector<std::string> command = options_of(question);
  command.insert(command.begin(), "nexo-files");
  return std::make_unique<Command>(command, nullptr, [done = std::move(done)](const Command::Result &result) {
    // Whoever only closes the window gets an answer without files.
    const bool worked = result.worked && !result.output.empty();
    if (!worked) std::fprintf(stderr, "nexo-files couldn't ask for files: %s\n", result.errors.c_str());
    done(read_answer(result.output), worked);
  });
}

FileQuestion background_question(const std::filesystem::path &current) {
  FileQuestion question;
  question.title = _("Picture as the background");
  question.filters = {{_("Pictures"), {"*.png", "*.jpg", "*.jpeg", "*.gif", "*.bmp", "*.svg"}}};
  question.where = current;
  return question;
}

unsigned long id_of(const N_Window &window) { return n_xid(&window); }

}  // namespace nde
