// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "file_dialog.hpp"

#include <filesystem>
#include <utility>

#include "file_work.hpp"

namespace nde {

namespace fs = std::filesystem;

FileDialog::FileDialog(Request request, const MimeTypes &types, Message message)
    : request_(std::move(request)), message_(std::move(message)) {
  window_ = ask_for_files(question_of(request_, types), [this](const FileAnswer &answer, bool worked) {
    answer_ = answer;
    worked_ = worked;
  });
}

void FileDialog::close() {
  window_.reset();
  answer_.emplace();
}

Message FileDialog::look() { return answer_ ? answer_with(*answer_) : nullptr; }

Message FileDialog::answer_with(const FileAnswer &answer) const {
  if (!worked_) return make_answer(message_.get(), Response::Failed, {}, nullptr);
  if (answer.files.empty()) return make_answer(message_.get(), Response::Cancelled, {}, nullptr);
  std::vector<fs::path> files = answer.files;
  if (request_.kind == Request::Kind::SaveSeveral) {
    const fs::path folder = files[0];
    files.clear();
    for (const std::string &name : request_.names) {
      const std::string free = free_name(folder, name.empty() ? "file" : name);
      if (free.empty()) return make_answer(message_.get(), Response::Failed, {}, nullptr);
      files.push_back(folder / free);
    }
  }
  return make_answer(message_.get(), Response::Done, files,
                     answer.filter < request_.filters.size() ? &request_.filters[answer.filter] : nullptr);
}

}  // namespace nde
