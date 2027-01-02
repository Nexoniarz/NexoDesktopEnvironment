// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "run_app.hpp"

#include <NTK/n_ask.H>

#include <cstring>

#include "appimage.hpp"
#include "i18n.hpp"
#include "launch.hpp"
#include "text.hpp"

namespace nde {

void run_app(const Apps &apps, const App &app, const std::vector<std::string> &wanted) {
  std::vector<std::string> command = wanted;
  if (app.terminal) {
    const App *terminal = terminal_app(apps);
    if (!terminal) return n_alert(_("There is no terminal to run %s in."), printable(app.name).c_str());
    command = terminal->command;
    command.emplace_back("-e");
    command.insert(command.end(), wanted.begin(), wanted.end());
  }
  if (const int error = launch(command, app.folder))
    n_alert(_("%s could not be started: %s"), printable(app.name).c_str(), std::strerror(error));
}

void open_file(const Apps &apps, const std::filesystem::path &file, const std::string &type) {
  if (is_appimage(file)) return run_appimage(file);
  const App *app = app_for_type(type, apps);
  if (!app)
    return n_alert(_("There is no program that opens %s."), printable(file.filename().string()).c_str());
  run_app(apps, *app, split_command(app->exec, *app, app->file, file.string()));
}

}  // namespace nde
