// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

#include "file_question.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "picture.hpp"
#include "pictures.hpp"
#include "quit_signals.hpp"
#include "properties.hpp"
#include "service.hpp"
#include "thumbnails.hpp"
#include "window.hpp"

namespace {

namespace fs = std::filesystem;

void quit() {
  while (N_Window *window = Ntk::first_window()) window->hide();
}

void use_texts(const char *domain) {
  bindtextdomain(domain, NEXO_LOCALE_DIR);
  bind_textdomain_codeset(domain, "UTF-8");
}

// A folder, a file to show in its folder, or an address of either.
fs::path path_of(const char *argument) {
  const auto files = nde::files_from_addresses(argument);
  std::error_code error;
  fs::path path = fs::absolute(files.empty() ? fs::path(argument) : files[0], error).lexically_normal();
  return !path.has_filename() && path.has_relative_path() ? path.parent_path() : path;
}

// Answers another program that wants files of the user (common/file_question.hpp).
int choose(nexo::Shared &shared) {
  const fs::path wanted = shared.question->where;
  std::error_code error;
  if (fs::is_directory(wanted, error)) shared.open_window({wanted});
  else if (fs::is_directory(wanted.parent_path(), error)) shared.open_window({wanted.parent_path()}, wanted);
  else shared.open_window({shared.folder_to_choose_in()});
  if (N_Window *window = Ntk::first_window(); window && shared.question->parent) {
    XSetTransientForHint(n_display, n_xid(window), shared.question->parent);
    XFlush(n_display);
  }
  Ntk::run();
  const std::string answer = nde::answer_text(shared.answer);
  const bool written = std::fwrite(answer.data(), 1, answer.size(), stdout) == answer.size();
  return written && std::fflush(stdout) == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  use_texts(NDE_TEXT_DOMAIN);
  use_texts("nde");  // of what the desktop's programs share

  constexpr int kUsageError = 2;
  std::vector<fs::path> paths;
  std::optional<nde::FileQuestion> question;
  std::vector<std::string> addresses;  // of drives in the network
  bool trash = false, computer = false, only_paths = false, properties = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (only_paths || !arg.starts_with('-')) {
      if (arg == "trash:" || arg == "trash:/" || arg == "trash:///") trash = true;
      else if (arg == "computer:" || arg == "computer:///") computer = true;
      else if (arg.find("://") != std::string_view::npos && !arg.starts_with("file:")) addresses.emplace_back(arg);
      else paths.push_back(path_of(argv[i]));
    } else if (arg == "--version") {
      std::printf("nexo-files %s\n", NEXO_FILES_VERSION);
      return 0;
    } else if (arg == "--help") {
      std::fputs(_("Usage: nexo-files [OPTION] [FOLDER | FILE | ADDRESS]...\n"
                   "The file manager of the Nexo Desktop Environment.\n\n"
                   "Opens a window for each folder; a file is shown in its folder, and\n"
                   "\"trash:\" is the trash, \"computer:\" all disks. An address is one of a drive in the network,\n"
                   "such as \"smb://nas/music\".\n\n"
                   "  --choose=open|folder|save  let the user choose files, and print their addresses\n"
                   "  --properties  only show what there is to know about the files\n"
                   "  --version  show the version and exit\n"
                   "  --help     show this help and exit\n"),
                 stdout);
      return 0;
    } else if (arg == "--properties") {
      properties = true;
    } else if (arg == "--") {
      only_paths = true;
    } else if (!nde::read_option(question, argv[i])) {
      std::fprintf(stderr, _("nexo-files: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }

  Ntk::lock();  // other threads will wake us
  n_register_images();
  n_message_hotspot(0);  // questions come in the middle, not under the mouse
  N_Image::RGB_scaling(NTK_RGB_SCALING_BILINEAR);  // for the thumbnails
  constexpr std::size_t kBiggestPicture = 512 * 1024 * 1024;  // unpacked; a small file can claim any size
  N_RGB_Image::max_size(kBiggestPicture);
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-files: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Files");
  nde::Thumbnails::read_with({nexo::is_picture, nexo::Picture::first});
  nexo::Shared shared;
  if (question) {
    if (!paths.empty()) question->where = paths[0];
    shared.question = std::move(question);
    return choose(shared);
  }
  if (properties) {
    std::vector<nexo::Item> items;
    for (const fs::path &path : paths)
      if (auto item = nexo::read_one(path, shared.types)) items.push_back(std::move(*item));
      else std::fprintf(stderr, _("nexo-files: there is no \"%s\"\n"), path.c_str());
    if (items.empty()) return 1;
    nexo::show_properties(items, shared);
    return Ntk::run();
  }
  if (shared.options.one_program) {
    std::vector<std::string> wanted;
    for (const fs::path &path : paths) wanted.push_back(nde::file_address(path));
    if (trash) wanted.emplace_back("trash:///");
    if (computer) wanted.emplace_back("computer:///");
    if (wanted.empty()) wanted.push_back(nde::file_address(shared.home));
    if (addresses.empty() && nexo::Service::ask_other(wanted)) return 0;
  }
  const nexo::Service service(shared);
  for (const fs::path &path : paths) {
    std::error_code error;
    if (fs::is_directory(path, error)) shared.open_window({path});
    else if (fs::exists(path, error)) shared.open_window({path.parent_path()}, path);
    else std::fprintf(stderr, _("nexo-files: there is no \"%s\"\n"), path.c_str());
  }
  if (trash) shared.open_window({{}, true});
  if (computer) shared.open_window({{}, false, {}, true});
  for (const std::string &address : addresses) shared.open_window({shared.home}, {}, address);
  if (!Ntk::first_window() && shared.options.keep_tabs) shared.open_kept_tabs();
  if (!Ntk::first_window()) shared.open_window({shared.home});
  return Ntk::run();
}
