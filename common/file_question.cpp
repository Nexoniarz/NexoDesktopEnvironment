// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "file_question.hpp"

#include <fnmatch.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>
#include <utility>

#include "file_work.hpp"

namespace nde {

namespace {

constexpr std::string_view kType = "type:";
constexpr std::array<std::pair<FileQuestion::Kind, std::string_view>, 3> kKinds{
    {{FileQuestion::Kind::Open, "open"}, {FileQuestion::Kind::Folder, "folder"}, {FileQuestion::Kind::Save, "save"}}};

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

bool is_type(std::string_view wanted, std::string_view type) {
  if (wanted == "*/*" || wanted == "application/octet-stream") return true;  // both stand for anything
  if (wanted.ends_with("/*")) return type.starts_with(wanted.substr(0, wanted.size() - 1));
  return type == wanted;
}

template <class Number>
bool read_number(std::string_view text, Number &out, int base = 10) {
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out, base);
  return error == std::errc() && end == text.data() + text.size();
}

// A name and its rules, with tabs between.
std::string filter_text(const FileQuestion::Filter &filter) {
  std::string out = filter.name;
  std::ranges::replace(out, '\t', ' ');
  for (const std::string &rule : filter.rules)
    if (rule.find('\t') == std::string::npos) out += "\t" + rule;
  return out;
}

FileQuestion::Filter read_filter(std::string_view text) {
  FileQuestion::Filter filter;
  bool first = true;
  while (true) {
    const auto tab = text.find('\t');
    const std::string part(text.substr(0, tab));
    if (std::exchange(first, false)) filter.name = part;
    else if (!part.empty()) filter.rules.push_back(part);
    if (tab == std::string_view::npos) return filter;
    text.remove_prefix(tab + 1);
  }
}

}  // namespace

bool fits(const FileQuestion::Filter &filter, std::string_view name, std::string_view type) {
  if (filter.rules.empty()) return true;
  const std::string low = lower(name);
  return std::ranges::any_of(filter.rules, [&](const std::string &rule) {
    if (rule.starts_with(kType)) return is_type(std::string_view(rule).substr(kType.size()), type);
    return fnmatch(lower(rule).c_str(), low.c_str(), 0) == 0;
  });
}

std::vector<std::string> options_of(const FileQuestion &question) {
  constexpr int kHex = 16;
  const auto kind = std::ranges::find(kKinds, question.kind, &std::pair<FileQuestion::Kind, std::string_view>::first);
  std::vector<std::string> out{"--choose=" + std::string(kind->second)};
  if (question.several) out.emplace_back("--several");
  if (!question.title.empty()) out.push_back("--title=" + question.title);
  if (!question.accept.empty()) out.push_back("--accept=" + question.accept);
  if (!question.name.empty()) out.push_back("--name=" + question.name);
  for (const FileQuestion::Filter &filter : question.filters) out.push_back("--filter=" + filter_text(filter));
  if (question.filter > 0) out.push_back("--filter-at=" + std::to_string(question.filter));
  if (question.parent > 0) {
    std::array<char, 2 * sizeof question.parent> text{};
    const auto end = std::to_chars(text.data(), text.data() + text.size(), question.parent, kHex).ptr;
    out.push_back("--parent=" + std::string(text.data(), end));
  }
  if (!question.where.empty()) out.insert(out.end(), {"--", question.where.string()});
  return out;
}

bool read_option(std::optional<FileQuestion> &question, const std::string &option) {
  constexpr int kHex = 16;
  const auto equals = option.find('=');
  const std::string name = option.substr(0, equals), value = equals == std::string::npos ? "" : option.substr(equals + 1);
  if (name == "--choose") {
    const auto kind = std::ranges::find(kKinds, std::string_view(value), &std::pair<FileQuestion::Kind, std::string_view>::second);
    if (kind == kKinds.end()) return false;
    question.emplace().kind = kind->first;
    return true;
  }
  if (!question) return false;
  if (name == "--several" && equals == std::string::npos) question->several = true;
  else if (name == "--title") question->title = value;
  else if (name == "--accept") question->accept = value;
  else if (name == "--name") question->name = value;
  else if (name == "--filter") question->filters.push_back(read_filter(value));
  else if (name == "--filter-at") return read_number(value, question->filter);
  else if (name == "--parent") return read_number(value, question->parent, kHex);
  else return false;
  return true;
}

std::string answer_text(const FileAnswer &answer) {
  std::string out = "filter=" + std::to_string(answer.filter) + "\n";
  for (const std::filesystem::path &file : answer.files) out += file_address(file) + "\n";
  return out;
}

FileAnswer read_answer(const std::string &text) {
  constexpr std::string_view kFilter = "filter=";
  FileAnswer answer;
  const auto end = text.find('\n');
  const std::string_view first = std::string_view(text).substr(0, end);
  if (end == std::string::npos || !first.starts_with(kFilter) || !read_number(first.substr(kFilter.size()), answer.filter)) return {};
  answer.files = files_from_addresses(text.substr(end + 1));
  return answer;
}

}  // namespace nde
