// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "options.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <tuple>
#include <utility>

#include "file_work.hpp"
#include "lines.hpp"

namespace nexo {

namespace {

constexpr std::string_view kKeyPrefix = "key-";

template <typename Kind>
using Names = std::vector<std::pair<Kind, std::string_view>>;

const Names<Layout> kLayouts{{Layout::Icons, "icons"}, {Layout::List, "list"}, {Layout::Beside, "beside"}};
const Names<Sort> kSorts{{Sort::Name, "name"}, {Sort::Size, "size"}, {Sort::Type, "type"}, {Sort::Time, "time"}};
const Names<Pictures> kPictures{{Pictures::Everywhere, "always"}, {Pictures::Local, "local"}, {Pictures::Never, "never"}};
const Names<Dates> kDates{{Dates::Plain, "plain"}, {Dates::Relative, "relative"}, {Dates::Long, "long"}, {Dates::Own, "own"}};
const Names<Scripts> kScripts{{Scripts::Never, "never"}, {Scripts::Ask, "ask"}, {Scripts::Run, "run"}};

const Names<Layout> &names(Layout) { return kLayouts; }
const Names<Sort> &names(Sort) { return kSorts; }
const Names<Pictures> &names(Pictures) { return kPictures; }
const Names<Dates> &names(Dates) { return kDates; }
const Names<Scripts> &names(Scripts) { return kScripts; }

template <typename Kind>
std::string text(Kind value) {
  for (const auto &[kind, name] : names(value))
    if (kind == value) return std::string(name);
  return {};
}
std::string text(bool on) { return on ? "yes" : "no"; }
std::string text(int number) { return std::to_string(number); }
std::string text(const std::string &words) { return words; }

// What makes no sense leaves the value as it was.
template <typename Kind>
void read(const std::string &from, Kind &value) {
  for (const auto &[kind, name] : names(value))
    if (name == from) value = kind;
}
void read(const std::string &from, bool &value) {
  if (from == "yes" || from == "no") value = from == "yes";
}
void read(const std::string &from, int &value) {
  int number = 0;
  const char *end = from.data() + from.size();
  if (const auto [at, error] = std::from_chars(from.data(), end, number); error == std::errc() && at == end) value = number;
}
void read(const std::string &from, std::string &value) { value = from; }

// Calls it with the name and the value of each option.
template <typename Of, typename Each>
void each_option(Of &o, const Each &each) {
  each("layout", o.look.layout);
  each("sort", o.look.sort);
  each("backwards", o.look.backwards);
  each("zoom", o.look.zoom);
  each("hidden", o.hidden);
  each("own-looks", o.own_looks);
  each("folders-first", o.folders_first);
  each("binary-sizes", o.binary_sizes);
  each("pictures", o.pictures);
  each("picture-size", o.picture_size);
  each("picture-frames", o.picture_frames);
  each("dates", o.dates);
  each("own-date", o.own_date);
  each("window-icon", o.window_icon);
  each("side-pane", o.side_pane);
  each("side-symbols", o.side_symbols);
  each("side-icon", o.side_icon);
  each("single-click", o.single_click);
  each("middle-opens-tab", o.middle_opens_tab);
  each("one-program", o.one_program);
  each("full-paths", o.full_paths);
  each("keep-tabs", o.keep_tabs);
  each("offer-delete", o.offer_delete);
  each("in-parts", o.in_parts);
  each("verify", o.verify);
  each("search-below", o.search_below);
  each("scripts", o.scripts);
}

int good_zoom(int zoom) { return std::clamp(zoom, 0, static_cast<int>(kIconSizes.size()) - 1); }

}  // namespace

Options read_options(const std::filesystem::path &file) {
  Options out;
  nde::read_lines(file, [&out](std::string_view name, const std::string &value) {
    if (name == "list" && value == "yes") out.look.layout = Layout::List;  // of the first version
    each_option(out, [&](std::string_view option, auto &into) {
      if (option == name) read(value, into);
    });
    if (!name.starts_with(kKeyPrefix)) return;
    for (const ActionInfo &info : actions())
      if (name.substr(kKeyPrefix.size()) == info.name)
        out.shortcuts[static_cast<std::size_t>(info.action)] = nde::parse_shortcuts(value);
  });
  out.look.zoom = good_zoom(out.look.zoom);
  out.picture_size = std::clamp(out.picture_size, 0, Options::kMostPictureSize);
  out.side_icon = std::clamp(out.side_icon, Options::kLeastSideIcon, Options::kMostSideIcon);
  return out;
}

std::string options_text(const Options &options) {
  std::string out;
  each_option(options, [&out](const char *name, const auto &value) { out += std::string(name) + "=" + text(value) + "\n"; });
  // Only those the user has changed: others may get better ones some day.
  for (const ActionInfo &info : actions())
    if (const auto &keys = options.shortcuts[static_cast<std::size_t>(info.action)]; keys != nde::parse_shortcuts(info.keys))
      out += std::string(kKeyPrefix) + info.name + "=" + nde::text_of(keys) + "\n";
  return out;
}

// "/home/me/Music=list time yes 2", the path as in addresses.
Looks read_looks(const std::filesystem::path &file) {
  Looks out;
  nde::read_lines(file, [&out](std::string_view name, const std::string &value) {
    Look look;
    std::array<std::string, 4> parts;
    std::string_view rest = value;
    for (std::string &part : parts) {
      part = rest.substr(0, rest.find(' '));
      rest.remove_prefix(std::min(part.size() + 1, rest.size()));
    }
    read(parts[0], look.layout);
    read(parts[1], look.sort);
    read(parts[2], look.backwards);
    read(parts[3], look.zoom);
    look.zoom = good_zoom(look.zoom);
    out[nde::unescape_path(std::string(name))] = look;
  });
  return out;
}

std::string looks_text(const Looks &looks) {
  std::string out;
  for (const auto &[folder, look] : looks)
    out += nde::escape_path(folder.string()) + "=" + text(look.layout) + " " + text(look.sort) + " " + text(look.backwards) +
           " " + text(look.zoom) + "\n";
  return out;
}

}  // namespace nexo
