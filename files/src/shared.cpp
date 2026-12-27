// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "shared.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "lines.hpp"
#include "window.hpp"

namespace nexo {

namespace {
constexpr const char *kOptions = "files.conf";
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
  nde::read_lines(nde::config_file(kOptions), [this](std::string_view name, const std::string &value) {
    if (name == "list") options.list = value == "yes";
    if (name == "hidden") options.hidden = value == "yes";
    if (name == "backwards") options.backwards = value == "yes";
    if (name == "sort") options.sort = value;
  });
}

Shared::~Shared() = default;

void Shared::save_options() const {
  const auto text = [](bool on) { return on ? "yes" : "no"; };
  if (!nde::write_file(nde::config_file(kOptions), std::string("list=") + text(options.list) + "\nhidden=" +
                                                       text(options.hidden) + "\nsort=" + options.sort +
                                                       "\nbackwards=" + text(options.backwards) + "\n"))
    std::fprintf(stderr, "nexo-files: cannot save %s\n", kOptions);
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
  window->hide();
  closed_.push_back(std::move(*it));
  windows_.erase(it);
  Ntk::add_timeout(0, [](void *self) { static_cast<Shared *>(self)->closed_.clear(); }, this);
}

bool Shared::save_network_drives() {
  changed();
  return nde::write_file(nde::config_file(kNetworkDrives), network_drives_text(network_drives));
}

void Shared::changed() {
  for (const auto &window : windows_) window->places_changed();
}

}  // namespace nexo
