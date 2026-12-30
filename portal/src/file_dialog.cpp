// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "file_dialog.hpp"

#include <NTK/N_Window.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/platform.H>

#include <charconv>
#include <cstdlib>
#include <string_view>
#include <system_error>
#include <utility>

#include "file_work.hpp"
#include "i18n.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

// "x11:3c00007": the window it belongs to.
std::optional<Window> window_of(std::string_view parent) {
  constexpr std::string_view kX11 = "x11:";
  constexpr int kHex = 16;
  if (!parent.starts_with(kX11)) return std::nullopt;
  parent.remove_prefix(kX11.size());
  unsigned id = 0;
  const auto [end, error] = std::from_chars(parent.data(), parent.data() + parent.size(), id, kHex);
  if (error != std::errc() || end != parent.data() + parent.size() || id == 0) return std::nullopt;
  return Window{id};
}

int type_of(const Request &request) {
  if (request.kind == Request::Kind::Save) return N_File_Chooser::CREATE;
  if (request.kind == Request::Kind::SaveSeveral) return N_File_Chooser::DIRECTORY | N_File_Chooser::CREATE;
  return (request.several ? N_File_Chooser::MULTI : 0) | (request.folder ? N_File_Chooser::DIRECTORY : 0);
}

std::string start_of(const Request &request) {
  std::error_code error;
  if (fs::is_directory(request.where, error)) return request.where.string();
  const char *home = std::getenv("HOME");
  return home && *home ? home : "/";
}

}  // namespace

FileDialog::FileDialog(Request request, const MimeTypes &types, Message message)
    : request_(std::move(request)), message_(std::move(message)) {
  const std::string filters = request_.folder ? "" : filter_text(request_.filters, types);
  const bool save = request_.kind != Request::Kind::Open;
  window_ = std::make_unique<N_File_Chooser>(start_of(request_).c_str(), filters.empty() ? "*" : filters.c_str(), type_of(request_),
                                             !request_.title.empty() ? request_.title.c_str() : save ? _("Save") : _("Open"));
  if (!request_.accept.empty()) window_->ok_label(printable(request_.accept).c_str());
  else window_->ok_label(save ? _("Save") : _("Open"));
  if (!filters.empty()) window_->filter_value(static_cast<int>(request_.filter));
  if (request_.kind == Request::Kind::Save && !request_.name.empty())
    window_->value((fs::path(start_of(request_)) / request_.name).c_str());
  show();
}

void FileDialog::show() {
  window_->show();
  const auto parent = window_of(request_.parent);
  N_Window *ours = Ntk::first_window();  // the chooser keeps its own to itself
  if (parent && ours && ours->shown()) {
    XSetTransientForHint(n_display, n_xid(ours), *parent);
    XFlush(n_display);
  }
}

void FileDialog::close() {
  closed_ = true;
  window_->hide();
}

std::vector<fs::path> FileDialog::chosen() const {
  std::vector<fs::path> files;
  for (int i = 1; i <= window_->count(); ++i) {
    const char *file = window_->value(i);
    if (!file || !*file) continue;
    fs::path path = fs::path(file).lexically_normal();
    if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();  // "/home/me/"
    if (path.is_absolute()) files.push_back(std::move(path));
  }
  return files;
}

Message FileDialog::look() {
  if (window_->shown()) return nullptr;
  if (closed_) return make_answer(message_.get(), Response::Cancelled, {}, nullptr);
  std::vector<fs::path> files = chosen();
  std::error_code error;
  if (request_.kind == Request::Kind::Save && !files.empty() && fs::exists(files[0], error)) {
    const std::string question = nde::format(_("There is a file \"%s\" already. Replace it?"), printable(files[0].filename().string()));
    if (n_choice("%s", _("Cancel"), _("Replace"), nullptr, question.c_str()) != 1 && !closed_) {
      show();
      return nullptr;
    }
    if (closed_) return make_answer(message_.get(), Response::Cancelled, {}, nullptr);
  }
  if (request_.kind == Request::Kind::SaveSeveral && !files.empty()) {
    const fs::path folder = files[0];
    files.clear();
    for (const std::string &name : request_.names) {
      const std::string free = free_name(folder, name.empty() ? "file" : name);
      if (free.empty()) return make_answer(message_.get(), Response::Failed, {}, nullptr);
      files.push_back(folder / free);
    }
  }
  const auto filter = static_cast<std::size_t>(std::max(0, window_->filter_value()));
  return make_answer(message_.get(), files.empty() ? Response::Cancelled : Response::Done, files,
                     filter < request_.filters.size() ? &request_.filters[filter] : nullptr);
}

}  // namespace nde
