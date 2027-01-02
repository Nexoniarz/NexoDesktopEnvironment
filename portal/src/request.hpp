// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What a program wants of a window for files, and what it gets.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "dbus.hpp"
#include "file_question.hpp"
#include "mime.hpp"

namespace nde {

struct Filter {
  enum : std::uint32_t { kPattern = 0, kType = 1 };
  std::string name;
  std::vector<std::pair<std::uint32_t, std::string>> rules;
  bool operator==(const Filter &) const = default;
};

struct Request {
  enum class Kind { Open, Save, SaveSeveral } kind = Kind::Open;
  std::string handle, parent, title, accept;
  bool several = false, folder = false;
  std::vector<Filter> filters;
  std::size_t filter = 0;
  std::filesystem::path where;  // a folder to start in
  std::string name;             // to save as
  std::vector<std::string> names;  // for SaveSeveral
};

// nullopt if the message isn't as it has to be.
std::optional<Request> read_request(DBusMessage *message, Request::Kind kind);

// What the file manager is asked. Types that nobody knows would hide everything, so they show all.
FileQuestion question_of(const Request &request, const MimeTypes &types);

enum class Response : std::uint32_t { Done = 0, Cancelled = 1, Failed = 2 };
Message make_answer(DBusMessage *to, Response response, const std::vector<std::filesystem::path> &files,
                    const Filter *filter);

}  // namespace nde
