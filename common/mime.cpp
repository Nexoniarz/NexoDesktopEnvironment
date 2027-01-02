// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "mime.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#include <utility>

namespace nde {

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
  for (char &ch : s)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return s;
}

bool looks_like_text(const fs::path &file) {
  std::array<char, 512> start{};
  std::ifstream in(file, std::ios::binary);
  if (!in) return false;
  in.read(start.data(), start.size());
  return std::find(start.begin(), start.begin() + in.gcount(), '\0') == start.begin() + in.gcount();
}

// The text of <comment xml:lang="pl">, or of the one without a language. These
// files are made by update-mime-database, always in the same way.
std::string comment_in(const std::string &xml, std::string_view language) {
  const std::string tag = language.empty() ? "<comment>" : "<comment xml:lang=\"" + std::string(language) + "\">";
  auto start = xml.find(tag);
  if (start == std::string::npos) return {};
  start += tag.size();
  const auto end = xml.find('<', start);
  if (end == std::string::npos) return {};
  std::string text = xml.substr(start, end - start);
  constexpr std::array<std::pair<std::string_view, char>, 5> kEntities{
      {{"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&amp;", '&'}}};  // the last one last
  for (const auto &[entity, letter] : kEntities)
    for (auto at = text.find(entity); at != std::string::npos; at = text.find(entity, at + 1))
      text.replace(at, entity.size(), 1, letter);
  return text;
}

}  // namespace

std::string MimeTypes::name_of(const std::string &type, std::string_view locale) const {
  if (type.find("..") != std::string::npos) return type;
  const std::string_view full = locale.substr(0, locale.find_first_of(".@")), language = full.substr(0, full.find('_'));
  for (const fs::path &folder : folders_) {
    std::ifstream in(folder / "mime" / (type + ".xml"), std::ios::binary);
    if (!in) continue;
    const std::string xml{std::istreambuf_iterator<char>(in), {}};
    for (const std::string_view wanted : {full, language, std::string_view()})
      if (std::string text = comment_in(xml, wanted); !text.empty()) return text;
  }
  return type;
}

std::vector<std::string> MimeTypes::patterns_of(const std::string &type) const {
  const bool all = type.ends_with("/*");
  const std::string wanted = all ? type.substr(0, type.size() - 1) : type;
  std::vector<std::string> out;
  for (const auto &[ending, glob] : endings_)
    if (all ? glob.type.starts_with(wanted) : glob.type == wanted) out.push_back("*" + ending);
  return out;
}

void MimeTypes::load(const std::vector<fs::path> &folders) {
  folders_ = folders;
  endings_.clear();
  names_.clear();
  generic_icons_.clear();
  for (const fs::path &folder : folders) {
    // Lines "50:text/x-python:*.py", some with ":cs" for a name in this case only.
    std::ifstream globs(folder / "mime" / "globs2");
    for (std::string line; std::getline(globs, line);) {
      const auto first = line.find(':');
      const auto second = first == std::string::npos ? first : line.find(':', first + 1);
      if (line.starts_with('#') || second == std::string::npos) continue;
      Glob glob{0, line.substr(first + 1, second - first - 1)};
      std::from_chars(line.data(), line.data() + first, glob.weight);
      std::string name = line.substr(second + 1);
      if (name.ends_with(":cs")) name.resize(name.size() - 3);
      const bool ending = name.starts_with("*.");
      if (ending) name.erase(0, 1);
      // Real patterns are a handful of rare types.
      if (name.empty() || name.find_first_of("*?[:") != std::string::npos) continue;
      auto &map = ending ? endings_ : names_;
      const auto [it, is_new] = map.try_emplace(lower(name), glob);
      if (!is_new && it->second.weight < glob.weight) it->second = glob;
    }
    std::ifstream icons(folder / "mime" / "generic-icons");
    for (std::string line; std::getline(icons, line);)
      if (const auto colon = line.find(':'); colon != std::string::npos)
        generic_icons_.try_emplace(line.substr(0, colon), line.substr(colon + 1));
  }
}

std::string MimeTypes::by_name(const std::string &name) const {
  if (const auto it = names_.find(name); it != names_.end()) return it->second.type;
  // The longest ending first: ".tar.gz" says more than ".gz".
  for (auto dot = name.find('.'); dot != std::string::npos; dot = name.find('.', dot + 1))
    if (const auto it = endings_.find(name.substr(dot)); it != endings_.end())
      return it->second.type;
  return {};
}

std::string MimeTypes::type_of(const fs::path &file) const {
  std::error_code error;
  const fs::file_status status = fs::status(file, error);
  if (fs::is_directory(status)) return "inode/directory";
  std::string type = by_name(lower(file.filename().string()));
  if (!type.empty()) return type;
  // Only a file: a pipe would wait for somebody to write.
  return fs::is_regular_file(status) && looks_like_text(file) ? "text/plain"
                                                              : "application/octet-stream";
}

std::string MimeTypes::type_by_name(const fs::path &file) const {
  const std::string type = by_name(lower(file.filename().string()));
  return type.empty() ? "application/octet-stream" : type;
}

std::vector<std::string> MimeTypes::icons_of(const std::string &type) const {
  if (type == "inode/directory") return {"folder"};
  std::vector<std::string> out{type};
  std::ranges::replace(out[0], '/', '-');
  if (const auto it = generic_icons_.find(type); it != generic_icons_.end())
    out.push_back(it->second);
  if (type.starts_with("folder-")) out.emplace_back("folder");  // no type, but what it is called in lists of disks
  out.push_back(type.substr(0, type.find('/')) + "-x-generic");
  out.emplace_back("text-x-generic");
  return out;
}

}  // namespace nde
