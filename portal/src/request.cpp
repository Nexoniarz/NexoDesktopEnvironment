// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "request.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <system_error>

#include "file_work.hpp"
#include "text.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMostFilters = 50, kMostRules = 200, kMostNames = 1000;

bool is(DBusMessageIter *it, int type) { return dbus_message_iter_get_arg_type(it) == type; }

// "x11:3c00007": the window it belongs to; 0 if it isn't one.
unsigned long window_of(std::string_view parent) {
  constexpr std::string_view kX11 = "x11:";
  constexpr int kHex = 16;
  if (!parent.starts_with(kX11)) return 0;
  parent.remove_prefix(kX11.size());
  std::uint32_t id = 0;
  const auto [end, error] = std::from_chars(parent.data(), parent.data() + parent.size(), id, kHex);
  return error == std::errc() && end == parent.data() + parent.size() ? id : 0;
}

// A name of a file: an array of bytes with a NUL at the end, as it may not be UTF-8.
std::string read_bytes(DBusMessageIter *it) {
  if (!is(it, DBUS_TYPE_ARRAY) || dbus_message_iter_get_element_type(it) != DBUS_TYPE_BYTE) return {};
  DBusMessageIter bytes;
  dbus_message_iter_recurse(it, &bytes);
  const char *data = nullptr;
  int length = 0;
  dbus_message_iter_get_fixed_array(&bytes, &data, &length);
  if (!data || length <= 0) return {};
  const std::string text(data, static_cast<std::size_t>(length));
  return text.substr(0, text.find('\0'));
}

// (sa(us))
Filter read_filter(DBusMessageIter *it) {
  Filter filter;
  if (!is(it, DBUS_TYPE_STRUCT)) return filter;
  DBusMessageIter parts, rules;
  dbus_message_iter_recurse(it, &parts);
  filter.name = read_string(&parts);
  if (!dbus_message_iter_next(&parts) || !is(&parts, DBUS_TYPE_ARRAY)) return filter;
  for (dbus_message_iter_recurse(&parts, &rules); is(&rules, DBUS_TYPE_STRUCT) && filter.rules.size() < kMostRules;
       dbus_message_iter_next(&rules)) {
    DBusMessageIter rule;
    dbus_message_iter_recurse(&rules, &rule);
    const auto kind = read_basic<dbus_uint32_t>(&rule, DBUS_TYPE_UINT32);
    dbus_message_iter_next(&rule);
    if (kind) filter.rules.emplace_back(*kind, read_string(&rule));
  }
  return filter;
}

bool read_flag(DBusMessageIter *value) { return read_basic<dbus_bool_t>(value, DBUS_TYPE_BOOLEAN).value_or(FALSE) != FALSE; }

// Only a name, not a way to another folder.
std::string plain_name(const std::string &text) {
  const std::string name = fs::path(text).filename().string();
  return name == "." || name == ".." ? "" : name;
}

void read_option(Request &request, std::optional<Filter> &current, const std::string &key, DBusMessageIter *value) {
  if (key == "accept_label") {
    request.accept = read_string(value);
    std::erase(request.accept, '_');  // GTK's sign for a letter to press
  } else if (key == "multiple") {
    request.several = read_flag(value);
  } else if (key == "directory") {
    request.folder = read_flag(value);
  } else if (key == "current_name") {
    request.name = plain_name(read_string(value));
  } else if (key == "current_folder") {
    request.where = read_bytes(value);
  } else if (key == "current_file") {
    const fs::path file = read_bytes(value);
    if (!file.is_absolute()) return;
    request.where = file.parent_path();
    request.name = file.filename().string();
  } else if (key == "current_filter") {
    current = read_filter(value);
  } else if (key == "filters" && is(value, DBUS_TYPE_ARRAY)) {
    DBusMessageIter each;
    for (dbus_message_iter_recurse(value, &each); is(&each, DBUS_TYPE_STRUCT) && request.filters.size() < kMostFilters;
         dbus_message_iter_next(&each))
      request.filters.push_back(read_filter(&each));
  } else if (key == "files" && is(value, DBUS_TYPE_ARRAY)) {
    DBusMessageIter each;
    for (dbus_message_iter_recurse(value, &each); is(&each, DBUS_TYPE_ARRAY) && request.names.size() < kMostNames;
         dbus_message_iter_next(&each))
      request.names.push_back(plain_name(read_bytes(&each)));
  }
}

void append_filter(DBusMessageIter *to, const Filter &filter) {
  DBusMessageIter parts, rules, rule;
  const char *name = filter.name.c_str();
  dbus_message_iter_open_container(to, DBUS_TYPE_STRUCT, nullptr, &parts);
  dbus_message_iter_append_basic(&parts, DBUS_TYPE_STRING, &name);
  dbus_message_iter_open_container(&parts, DBUS_TYPE_ARRAY, "(us)", &rules);
  for (const auto &[kind, text] : filter.rules) {
    const dbus_uint32_t number = kind;
    const char *pattern = text.c_str();
    dbus_message_iter_open_container(&rules, DBUS_TYPE_STRUCT, nullptr, &rule);
    dbus_message_iter_append_basic(&rule, DBUS_TYPE_UINT32, &number);
    dbus_message_iter_append_basic(&rule, DBUS_TYPE_STRING, &pattern);
    dbus_message_iter_close_container(&rules, &rule);
  }
  dbus_message_iter_close_container(&parts, &rules);
  dbus_message_iter_close_container(to, &parts);
}

}  // namespace

std::optional<Request> read_request(DBusMessage *message, Request::Kind kind) {
  DBusMessageIter it;
  if (!dbus_message_has_signature(message, "osssa{sv}") || !dbus_message_iter_init(message, &it)) return std::nullopt;
  Request request;
  request.kind = kind;
  request.handle = read_string(&it);
  dbus_message_iter_next(&it);
  dbus_message_iter_next(&it);  // the name of the program says nothing to people
  request.parent = read_string(&it);
  dbus_message_iter_next(&it);
  request.title = printable(read_string(&it));
  dbus_message_iter_next(&it);
  std::optional<Filter> current;
  read_dict(&it, [&](const std::string &key, DBusMessageIter *value) { read_option(request, current, key, value); });
  if (current) {
    const auto at = std::ranges::find(request.filters, *current);
    request.filter = static_cast<std::size_t>(at - request.filters.begin());
    if (at == request.filters.end()) request.filters.push_back(*current);
  }
  if (!request.where.is_absolute()) request.where.clear();
  return request;
}

FileQuestion question_of(const Request &request, const MimeTypes &types) {
  FileQuestion question;
  question.kind = request.kind == Request::Kind::Save                             ? FileQuestion::Kind::Save
                  : request.kind == Request::Kind::SaveSeveral || request.folder ? FileQuestion::Kind::Folder
                                                                                  : FileQuestion::Kind::Open;
  question.several = request.several && request.kind == Request::Kind::Open;
  question.title = request.title;
  question.accept = printable(request.accept);
  question.name = request.name;
  question.filter = request.filter;
  question.where = request.where;
  question.parent = window_of(request.parent);
  for (const Filter &filter : request.filters) {
    FileQuestion::Filter &to = question.filters.emplace_back(printable(filter.name));
    for (const auto &[kind, text] : filter.rules) to.rules.push_back(kind == Filter::kPattern ? text : "type:" + text);
    if (std::ranges::any_of(filter.rules, [&types](const auto &rule) { return rule.first == Filter::kType && types.patterns_of(rule.second).empty(); }))
      to.rules.clear();
  }
  return question;
}

Message make_answer(DBusMessage *to, Response response, const std::vector<fs::path> &files, const Filter *filter) {
  Message answer(dbus_message_new_method_return(to));
  if (!answer) return answer;
  const auto number = static_cast<dbus_uint32_t>(response);
  DBusMessageIter it, dict, entry, value, list;
  dbus_message_iter_init_append(answer.get(), &it);
  dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &number);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
  if (response == Response::Done) {
    const char *key = "uris";
    dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "as", &value);
    dbus_message_iter_open_container(&value, DBUS_TYPE_ARRAY, "s", &list);
    for (const fs::path &file : files) {
      const std::string address = file_address(file);
      const char *text = address.c_str();
      dbus_message_iter_append_basic(&list, DBUS_TYPE_STRING, &text);
    }
    dbus_message_iter_close_container(&value, &list);
    dbus_message_iter_close_container(&entry, &value);
    dbus_message_iter_close_container(&dict, &entry);
  }
  if (response == Response::Done && filter) {
    const char *key = "current_filter";
    dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "(sa(us))", &value);
    append_filter(&value, *filter);
    dbus_message_iter_close_container(&entry, &value);
    dbus_message_iter_close_container(&dict, &entry);
  }
  dbus_message_iter_close_container(&it, &dict);
  return answer;
}

}  // namespace nde
