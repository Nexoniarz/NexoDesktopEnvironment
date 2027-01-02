// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#pragma once

#include <functional>
#include <memory>

#include "command.hpp"
#include "file_question.hpp"

class N_Window;

namespace nde {

// Opens a window of the file manager to choose files in. `done` comes once, with
// no files if the user didn't want to; `worked` is false if there was no window.
// It may delete the command. Deleting it before closes the window.
std::unique_ptr<Command> ask_for_files(const FileQuestion &question, std::function<void(const FileAnswer &, bool worked)> done);

// For what several programs ask.
FileQuestion background_question(const std::filesystem::path &current);  // a picture; empty if there is none yet

// For FileQuestion::parent.
unsigned long id_of(const N_Window &window);

}  // namespace nde
