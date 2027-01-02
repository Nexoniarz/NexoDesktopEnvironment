// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include <NTK/n_ask.H>

#include <cstdlib>
#include <system_error>
#include <utility>

#include <unistd.h>

#include "choose_bar.hpp"
#include "i18n.hpp"
#include "text.hpp"
#include "window.hpp"

// A window in which files are chosen for another program.

namespace nexo {

namespace fs = std::filesystem;

namespace {

using Kind = nde::FileQuestion::Kind;

bool is_real(const Item &item) { return item.address.empty(); }

}  // namespace

void FilesWindow::make_choose_bar() {
  bar_ = new ChooseBar(*shared_.question, {.accept = [this] { accept(); },
                                           .cancel = [this] { close(); },
                                           .filter_changed = [this] { each_pane([this](Pane &pane) { show_items(pane); }); }});
}

bool FilesWindow::is_offered(const Item &item) const {
  if (!shared_.question || item.folder) return true;
  const nde::FileQuestion &question = *shared_.question;
  if (question.kind == Kind::Folder) return false;
  const std::size_t at = bar_->filter();
  return at >= question.filters.size() || nde::fits(question.filters[at], item.name, item.type);
}

// Empty if the present selection isn't what was asked for.
std::vector<fs::path> FilesWindow::chosen_files() const {
  const Place &place = here().place;
  if (place.trash) return {};
  const std::vector<Item> items = here().view->selected();
  const bool folders = shared_.question->kind == Kind::Folder;
  if (folders && items.empty() && place.is_folder()) return {place.folder};
  std::vector<fs::path> out;
  for (const Item &item : items) {
    if (!is_real(item) || item.folder != folders) return {};
    out.push_back(item.path);
  }
  return out.size() > 1 && !shared_.question->several ? std::vector<fs::path>() : out;
}

void FilesWindow::show_what_is_chosen() {
  if (shared_.question->kind == Kind::Save) return bar_->can_accept(here().place.is_folder());
  const std::vector<Item> items = here().view->selected();
  bar_->can_accept((items.size() == 1 && items[0].folder) || !chosen_files().empty());
}

void FilesWindow::take_name() {
  if (!shared_.question || shared_.question->kind != Kind::Save) return;
  const std::vector<Item> items = here().view->selected();
  if (items.size() == 1 && !items[0].folder && is_real(items[0])) bar_->name(items[0].name);
}

void FilesWindow::accept() {
  if (shared_.question->kind == Kind::Save) return accept_name();
  std::vector<fs::path> files = chosen_files();
  if (!files.empty()) return answer(std::move(files));
  const std::vector<Item> items = here().view->selected();
  if (items.size() == 1 && items[0].folder) open_selected();
}

void FilesWindow::accept_name() {
  std::string name = bar_->name();
  if (name.empty() || !here().place.is_folder()) return bar_->edit_name();
  const char *home = std::getenv("HOME");
  if (home && (name == "~" || name.starts_with("~/"))) name.replace(0, 1, home);
  fs::path file = (here().place.folder / name).lexically_normal();  // a whole path stays as it is
  if (!file.has_filename()) file = file.parent_path();
  std::error_code error;
  if (fs::is_directory(file, error)) {
    bar_->name(shared_.question->name);
    return go({file});
  }
  const fs::path folder = file.parent_path();
  const std::string shown = nde::printable(file.filename().string());
  if (!fs::is_directory(folder, error)) return n_alert(_("There is no %s."), nde::printable(folder.string()).c_str());
  if (access(folder.c_str(), W_OK) != 0) return n_alert(_("Nothing can be saved in %s."), nde::printable(folder.string()).c_str());
  if (fs::exists(fs::symlink_status(file, error)) &&
      n_choice("%s", _("Cancel"), _("Replace"), nullptr,
               nde::format(_("There is a file \"%s\" already. Replace it?"), shown).c_str()) != 1)
    return bar_->edit_name();
  answer({file});
}

bool FilesWindow::accept_typed(const fs::path &path) {
  std::error_code error;
  const fs::path file = (here().place.folder / path).lexically_normal();
  if (!shared_.question || shared_.question->kind != Kind::Open || !fs::is_regular_file(file, error)) return false;
  answer({file});
  return true;
}

void FilesWindow::answer(std::vector<fs::path> files) {
  shared_.answer = {std::move(files), bar_->filter()};
  shared_.keep_chosen_folder(shared_.question->kind == Kind::Folder ? shared_.answer.files[0] : shared_.answer.files[0].parent_path());
  close();
}

}  // namespace nexo
