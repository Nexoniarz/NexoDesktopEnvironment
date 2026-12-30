// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "shared.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <system_error>
#include <utility>

#include "file_view.hpp"
#include "file_work.hpp"
#include "lines.hpp"
#include "preferences.hpp"
#include "window.hpp"

namespace nexo {

namespace {
constexpr const char *kOptions = "files.conf";
constexpr const char *kLooks = "folder-looks.conf";
constexpr const char *kTabs = "files-tabs.conf";
constexpr const char *kChosen = "files-chosen.conf";
constexpr const char *kNetworkDrives = "network-drives.conf";
}  // namespace

Shared::Shared()
    : drives([this] { changed(); }), settings([this] {
        for (const auto &window : windows_) window->redraw();  // the theme may be another one
      }) {
  const char *user_home = std::getenv("HOME");
  home = user_home && *user_home == '/' ? std::filesystem::path(user_home).lexically_normal() : "/";
  data_home = nde::data_folders().front();
  bookmarks_file = nde::config_folders().front() / "gtk-3.0" / "bookmarks";  // where most programs have them
  types.load(nde::data_folders());
  network_drives = read_network_drives(nde::config_file(kNetworkDrives));
  options = read_options(nde::config_file(kOptions));
  looks_ = read_looks(nde::config_file(kLooks));
  use_texts_of(options);
}

Shared::~Shared() = default;

void Shared::options_changed() {
  if (!nde::write_file(nde::config_file(kOptions), options_text(options)))
    std::fprintf(stderr, "nexo-files: cannot save %s\n", kOptions);
  use_texts_of(options);
  for (const auto &window : windows_) window->options_changed();
}

void Shared::show_preferences() {
  if (!preferences_) {
    N_Group::current(nullptr);
    preferences_ = std::make_unique<Preferences>(options, [this] { options_changed(); });
  }
  preferences_->show();
}

Look Shared::look_of(const Place &place) const {
  const auto it = options.own_looks ? looks_.find(address_of(place)) : looks_.end();
  return it == looks_.end() ? options.look : it->second;
}

void Shared::set_look(const Place &place, const Look &look) {
  if (options.own_looks) {
    constexpr std::size_t kMost = 1000;
    if (looks_.size() >= kMost) looks_.erase(looks_.begin());
    looks_[address_of(place)] = look;
    if (!nde::write_file(nde::config_file(kLooks), looks_text(looks_)))
      std::fprintf(stderr, "nexo-files: cannot save %s\n", kLooks);
  } else {
    options.look = look;
  }
  options_changed();
}

void Shared::leave(const std::filesystem::path &root) {
  for (const auto &window : windows_) window->leave(root);
}

std::vector<std::filesystem::path> Shared::trashes() const {
  std::vector<std::filesystem::path> out{data_home / "Trash"};
  for (const nde::Drive &drive : drives.all())
    if (!drive.place.empty())
      for (std::filesystem::path &trash : nde::trashes_of_disk(drive.place)) out.push_back(std::move(trash));
  return out;
}

std::string address_of(const Place &place) {
  if (place.trash) return "trash:///";
  if (place.computer) return "computer:///";
  return place.network.empty() ? place.folder.string() : place.network;
}

std::optional<Place> place_at(const std::string &address) {
  const auto is = [&address](std::string_view scheme) {
    return address.starts_with(scheme) && address.find_first_not_of('/', scheme.size()) == std::string::npos;
  };
  if (is("trash:")) return Place{{}, true};
  if (is("computer:")) return Place{{}, false, {}, true};
  if (address.starts_with("network:")) return Place{{}, false, "network:///"};
  if (const std::string server = clean_address(address); !server.empty() && is_server(server)) return Place{{}, false, server};
  std::error_code error;
  if (address.starts_with('/') && std::filesystem::is_directory(address, error)) return Place{address};
  return std::nullopt;
}

nde::Apps &Shared::fresh_apps() {
  apps_.load(nde::data_folders(), nde::AppContext::from_environment());
  return apps_;
}

void Shared::open_window(const Place &place, const std::filesystem::path &select, const std::string &address) {
  N_Group::current(nullptr);
  windows_.push_back(std::make_unique<FilesWindow>(*this, place, select));
  windows_.back()->show();
  if (!address.empty()) windows_.back()->go_to(address);
}

void Shared::close_window(FilesWindow *window) {
  const auto it = std::ranges::find(windows_, window, &std::unique_ptr<FilesWindow>::get);
  if (it == windows_.end()) return;
  if (last_ == window) last_ = nullptr;
  window->hide();
  if (windows_.size() == 1 && preferences_) preferences_->hide();  // or the program would stay
  closed_.push_back(std::move(*it));
  windows_.erase(it);
  Ntk::add_timeout(0, [](void *self) { static_cast<Shared *>(self)->closed_.clear(); }, this);
}

void Shared::open_tabs(const std::vector<Place> &places) {
  if (places.empty()) return;
  if (!last_ && !windows_.empty()) last_ = windows_.back().get();
  std::size_t from = 0;
  if (!last_) {
    open_window(places[from++]);
    last_ = windows_.back().get();
  }
  for (; from < places.size(); ++from) last_->open_tab(places[from]);
  last_->show();
}

void Shared::keep_tabs(const std::vector<Place> &places, std::size_t at) const {
  std::string text = "at=" + std::to_string(at) + "\n";
  for (const Place &place : places) text += "tab=" + nde::escape_path(address_of(place)) + "\n";
  static_cast<void>(nde::write_file(nde::config_file(kTabs), text));  // not worth a question
}

std::filesystem::path Shared::folder_to_choose_in() const {
  std::filesystem::path folder;
  nde::read_lines(nde::config_file(kChosen), [&folder](std::string_view name, const std::string &value) {
    if (name == "folder") folder = nde::unescape_path(value);
  });
  std::error_code error;
  return folder.is_absolute() && std::filesystem::is_directory(folder, error) ? folder : home;
}

void Shared::keep_chosen_folder(const std::filesystem::path &folder) const {
  static_cast<void>(nde::write_file(nde::config_file(kChosen), "folder=" + nde::escape_path(folder.string()) + "\n"));  // only a comfort
}

void Shared::open_kept_tabs() {
  std::vector<Place> places;
  std::size_t at = 0;
  nde::read_lines(nde::config_file(kTabs), [&](std::string_view name, const std::string &value) {
    constexpr std::size_t kMost = 50;
    if (name == "at") at = std::strtoul(value.c_str(), nullptr, 10);
    if (name != "tab" || places.size() >= kMost) return;
    if (const auto place = place_at(nde::unescape_path(value))) places.push_back(*place);
  });
  if (places.empty()) return;
  open_tabs(places);
  windows_.back()->choose_tab(at);
}

bool Shared::save_network_drives() {
  changed();
  return nde::write_file(nde::config_file(kNetworkDrives), network_drives_text(network_drives));
}

void Shared::changed() {
  for (const auto &window : windows_) window->places_changed();
}

}  // namespace nexo
