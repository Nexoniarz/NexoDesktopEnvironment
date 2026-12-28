// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "theme_import.hpp"

#include <NTK/N_File_Chooser.H>
#include <NTK/Ntk.H>
#include <stdlib.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string_view>
#include <system_error>
#include <utility>

#include "apps.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "lines.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr int kDeepest = 4;           // archives have a folder or two around the themes
constexpr double kPatience = 300;     // seconds; large icon themes have 100 000 files

FoundTheme look_at(const fs::path &folder) {
  FoundTheme out{folder, folder.filename().string()};
  std::error_code error;
  out.cursors = fs::is_directory(folder / "cursors", error);
  for (const char *gtk : {"gtk-2.0", "gtk-3.0", "gtk-4.0"}) out.gtk = out.gtk || fs::is_directory(folder / gtk, error);
  read_lines(folder / "index.theme", [&out](std::string_view key, const std::string &value) {
    if (key == "Directories" && !value.empty()) out.icons = true;
  });
  return out;
}

bool good_name(const std::string &name) {
  constexpr std::size_t kLongest = 255;
  return !name.empty() && name.size() <= kLongest && name.front() != '.' && name.front() != '-' && printable(name) == name &&
         name.find('/') == std::string::npos;
}

void search(const fs::path &folder, int depth, std::vector<FoundTheme> &out) {
  std::error_code error;
  std::vector<fs::path> folders;
  for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error)) {
    std::error_code link;
    if (!it->is_symlink(link) && it->is_directory(link)) folders.push_back(it->path());
  }
  std::ranges::sort(folders);
  for (const fs::path &one : folders) {
    FoundTheme theme = look_at(one);
    if (theme.icons || theme.cursors || theme.gtk) out.push_back(std::move(theme));
    else if (depth < kDeepest) search(one, depth + 1, out);
  }
}

}  // namespace

std::vector<FoundTheme> find_themes_in(const fs::path &folder, const std::string &outer_name) {
  FoundTheme whole = look_at(folder);
  if (whole.icons || whole.cursors || whole.gtk) {
    whole.name = outer_name;
    return {whole};
  }
  std::vector<FoundTheme> out;
  search(folder, 1, out);
  return out;
}

bool make_harmless(const fs::path &folder) {
  std::error_code error;
  std::vector<fs::path> bad;
  fs::recursive_directory_iterator it(folder, error);
  for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
    std::error_code problem;
    const fs::file_status status = it->symlink_status(problem);
    if (problem) return false;
    if (fs::is_symlink(status)) {
      const fs::path target = fs::read_symlink(it->path(), problem);
      const fs::path inside = (it->path().parent_path() / target).lexically_normal().lexically_relative(folder.lexically_normal());
      if (problem || target.is_absolute() || inside.empty() || *inside.begin() == "..") bad.push_back(it->path());
    } else if (fs::is_directory(status)) {
      // Some archives have folders that even their owner can't go into.
      fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, problem);
      if (problem) return false;
    } else if (!fs::is_regular_file(status)) {
      bad.push_back(it->path());
    }
  }
  for (const fs::path &file : bad) fs::remove(file, error);
  return !error;
}

std::string archive_name(const fs::path &file) {
  const std::string name = file.filename().string();
  for (const std::string_view end : {".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar", ".tgz", ".txz", ".tbz2", ".tbz", ".zip"})
    if (name.size() > end.size() && plain(name).ends_with(end)) return name.substr(0, name.size() - end.size());
  return {};
}

ThemeImport::ThemeImport(const fs::path &source, const fs::path &home, std::function<void(const Result &)> done)
    : home_(home), done_(std::move(done)) {
  start(source);
}

ThemeImport::~ThemeImport() {
  Ntk::remove_timeout(on_done, this);
  command_.reset();  // it may be writing there
  std::error_code error;
  if (!unpacked_.empty()) fs::remove_all(unpacked_, error);  // hidden; what stays does no harm
}

void ThemeImport::start(const fs::path &source) {
  std::error_code error;
  const bool folder = fs::is_directory(source, error);
  name_ = folder ? source.filename().string() : archive_name(source);
  if (name_.empty()) return fail(_("This isn't an archive with a theme. Those are .tar.gz, .tar.xz, .tar.bz2, .tar.zst or .zip."));
  // On the disk where they are to be, so that they can simply be moved there.
  fs::create_directories(home_ / ".icons", error);
  std::string made = (home_ / ".icons" / ".nexo-import-XXXXXX").string();
  if (!mkdtemp(made.data())) return fail(nde::format(_("There is no place for it: %s"), std::strerror(errno)));
  unpacked_ = made;
  std::vector<std::string> words;
  if (folder) {
    words = {"cp", "-R", "-P", "--", source.string(), made + "/" + (good_name(name_) ? name_ : "theme")};
  } else if (has_program("bsdtar")) {  // it knows all of them
    words = {"bsdtar", "-x", "-f", source.string(), "-C", made, "--no-same-owner", "--no-same-permissions"};
  } else if (plain(source.string()).ends_with(".zip")) {
    words = {"unzip", "-q", "-o", source.string(), "-d", made};
  } else {
    words = {"tar", "-x", "-f", source.string(), "-C", made, "--no-same-owner", "--no-same-permissions"};
  }
  if (!has_program(words.front())) return fail(nde::format(_("The program %s is needed for this, and isn't installed."), words.front()));
  command_ = std::make_unique<Command>(words, std::function<void(std::string &)>(), [this](const Command::Result &result) { unpacked(result); },
                                       kPatience);
}

void ThemeImport::fail(const std::string &trouble) {
  result_.trouble = trouble;
  Ntk::add_timeout(0, on_done, this);
}

void ThemeImport::on_done(void *data) {
  auto *self = static_cast<ThemeImport *>(data);
  const auto done = std::move(self->done_);
  const Result result = std::move(self->result_);
  done(result);
}

void ThemeImport::unpacked(const Command::Result &result) {
  if (!result.worked) return fail(_("The archive can't be unpacked; it may not be complete."));
  if (!make_harmless(unpacked_)) return fail(_("The files of the theme can't be read."));
  result_ = install();
  Ntk::add_timeout(0, on_done, this);
}

ThemeImport::Result ThemeImport::install() const {
  Result out;
  for (FoundTheme &theme : find_themes_in(unpacked_, name_)) {
    if (!good_name(theme.name)) continue;
    // A theme for GTK may have icons in the same folder; then it is in both places.
    std::vector<fs::path> places;
    if (theme.icons || theme.cursors) places.push_back(home_ / ".icons");
    if (theme.gtk) places.push_back(home_ / ".themes");
    bool good = true;
    for (std::size_t i = 0; i < places.size() && good; ++i) {
      std::error_code error;
      fs::create_directories(places[i], error);
      const fs::path target = places[i] / theme.name;
      // An older one goes to the trash, not away.
      if (fs::exists(fs::symlink_status(target, error)) && move_to_trash(target, data_folders().front()) != 0) {
        out.trouble = nde::format(_("The theme %s is there already, and can't be replaced."), theme.name);
        good = false;
        break;
      }
      if (i + 1 < places.size()) fs::copy(theme.folder, target, fs::copy_options::recursive | fs::copy_options::copy_symlinks, error);
      else fs::rename(theme.folder, target, error);
      if (error == std::errc::cross_device_link) {
        error.clear();
        fs::copy(theme.folder, target, fs::copy_options::recursive | fs::copy_options::copy_symlinks, error);
      }
      if (error) {
        out.trouble = nde::format(_("There is no place for it: %s"), error.message());
        good = false;
      }
      theme.folder = i + 1 < places.size() ? theme.folder : target;
    }
    if (good) out.themes.push_back(theme);
  }
  if (out.themes.empty() && out.trouble.empty()) out.trouble = _("There is no theme in it for pointers, icons or GTK.");
  return out;
}

std::string choose_archive() {
  // TRANSLATORS: the kinds of files in a file chooser; keep what is in the brackets
  const char *file = n_file_chooser(_("Archive with a theme"), _("Archives (*.{gz,xz,bz2,zst,tar,tgz,txz,tbz,tbz2,zip})"), nullptr);
  if (!file) return {};
  std::error_code error;
  const fs::path path = fs::absolute(file, error);
  return error ? std::string() : path.string();
}

}  // namespace nde
