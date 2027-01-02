// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/N_Image.H>
#include <NTK/N_RGB_Image.H>
#include <NTK/N_Shared_Image.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <clocale>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <vector>

#include "file_work.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "picture.hpp"
#include "pictures.hpp"
#include "quit_signals.hpp"
#include "thumbnails.hpp"
#include "window.hpp"

namespace {

namespace fs = std::filesystem;

void quit() {
  while (N_Window *window = Ntk::first_window()) window->hide();
}

fs::path path_of(const char *argument) {
  const auto files = nde::files_from_addresses(argument);
  std::error_code error;
  return fs::absolute(files.empty() ? fs::path(argument) : files[0], error).lexically_normal();
}

}  // namespace

int main(int argc, char **argv) {
  std::setlocale(LC_ALL, "");
  bindtextdomain("nde", NDE_LOCALE_DIR);
  bind_textdomain_codeset("nde", "UTF-8");
  textdomain("nde");
  bindtextdomain("nexo-files", NDE_LOCALE_DIR);  // of the view that both programs have
  bind_textdomain_codeset("nexo-files", "UTF-8");

  constexpr int kUsageError = 2;
  std::vector<fs::path> files;
  bool only_files = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (only_files || !arg.starts_with('-')) {
      files.push_back(path_of(argv[i]));
    } else if (arg == "--version") {
      std::printf("nexo-viewer %s\n", NDE_VERSION);
      return 0;
    } else if (arg == "--help") {
      std::fputs(_("Usage: nexo-viewer [OPTION] [PICTURE | FOLDER]...\n"
                   "Shows pictures: PNG, JPEG, GIF, WebP, AVIF, TIFF, BMP, SVG, PPM and others.\n\n"
                   "With one, the others in its folder come before and after it; with\n"
                   "several, only those. Of a folder, or without any, all pictures are\n"
                   "shown to choose from.\n\n"
                   "  --version    show the version and exit\n"
                   "  --help       show this help and exit\n"),
                 stdout);
      return 0;
    } else if (arg == "--") {
      only_files = true;
    } else {
      std::fprintf(stderr, _("nexo-viewer: unknown option \"%s\"\n"), argv[i]);
      return kUsageError;
    }
  }

  Ntk::lock();  // other threads will wake us
  n_register_images();
  n_message_hotspot(0);  // questions come in the middle, not under the mouse
  N_Image::RGB_scaling(NTK_RGB_SCALING_BILINEAR);
  constexpr std::size_t kBiggestPicture = 1024UL * 1024 * 1024;  // unpacked; a small file can claim any size
  N_RGB_Image::max_size(kBiggestPicture);
  n_open_display();
  if (!nde::on_quit_signals(quit)) {
    std::fputs("nexo-viewer: cannot set up signals\n", stderr);
    return 1;
  }
  nde::set_program_icon("org.nexodesktop.Viewer");
  nde::Thumbnails::read_with({nexo::is_picture, nexo::Picture::first});
  nde::MimeTypes types;
  types.load(nde::data_folders());
  nexo::ViewerWindow window(types);
  window.show();
  if (files.size() > 1) window.only(files);
  else window.open(files.empty() ? fs::path() : files[0]);
  return Ntk::run();
}
