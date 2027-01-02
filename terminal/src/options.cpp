// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "options.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <span>

#include "lines.hpp"

namespace nexo {

namespace {

constexpr const char *kFile = "terminal.conf";
constexpr std::string_view kKeyPrefix = "key.";

constexpr const char *kTitles[] = {"program", "program-first", "own-first", "own"};
constexpr const char *kBars[] = {"sometimes", "always", "never"};
constexpr const char *kShapes[] = {"block", "underline", "bar"};
constexpr const char *kGrounds[] = {"colour", "see-through", "picture"};
constexpr const char *kErase[] = {"delete", "control-h", "sequence"};
constexpr const char *kClicks[] = {"menu", "paste"};

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r";
  const std::size_t first = text.find_first_not_of(kSpace);
  return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(kSpace) + 1 - first);
}

std::optional<std::uint32_t> parse_colour(std::string_view text) {
  std::uint32_t out = 0;
  if (text.size() != 7 || text[0] != '#') return std::nullopt;
  const char *const end = text.data() + text.size();
  const auto [at, error] = std::from_chars(text.data() + 1, end, out, 16);
  return error == std::errc() && at == end ? std::optional(out) : std::nullopt;
}

std::string text_of(std::uint32_t colour) {
  std::array<char, 16> out{};
  const int length = std::snprintf(out.data(), out.size(), "#%06x", static_cast<unsigned>(colour & 0xffffffU));
  return length < 0 ? std::string() : std::string(out.data());
}

// Spaces at the ends would be lost, and what isn't a letter can't be read.
std::string text_of(const std::u32string &characters) {
  std::string out;
  for (const char32_t c : characters) {
    if (c == U' ') out += "\\s";
    else if (c == U'\t') out += "\\t";
    else if (c == U'\\') out += "\\\\";
    else vt::append_utf8(out, c);
  }
  return out;
}

std::u32string unescaped(std::string_view text) {
  std::u32string out;
  bool escape = false;
  for (const char32_t c : vt::characters_of(text)) {
    if (!escape && c == U'\\') {
      escape = true;
      continue;
    }
    out += !escape ? c : c == U's' ? U' ' : c == U't' ? U'\t' : c;
    escape = false;
  }
  return out;
}

// Reads one line of the file into the option of that name.
struct Reader {
  std::string_view name, value;

  bool mine(const char *wanted) const { return name == wanted; }
  void operator()(const char *key, std::string &to) const { if (mine(key)) to = value; }
  void operator()(const char *key, bool &to) const {
    if (mine(key) && (value == "yes" || value == "no")) to = value == "yes";
  }
  void operator()(const char *key, int &to, int least, int most) const {
    int number = 0;
    const char *const end = value.data() + value.size();
    if (!mine(key)) return;
    const auto [at, error] = std::from_chars(value.data(), end, number);
    if (error == std::errc() && at == end) to = std::clamp(number, least, most);
  }
  void operator()(const char *key, std::uint32_t &to) const { if (mine(key)) to = parse_colour(value).value_or(to); }
  void operator()(const char *key, std::optional<std::uint32_t> &to) const { if (mine(key)) to = parse_colour(value); }
  void operator()(const char *key, std::u32string &to) const { if (mine(key)) to = unescaped(value); }
  template <typename Kind>
  void operator()(const char *key, Kind &to, std::span<const char *const> names) const {
    if (!mine(key)) return;
    const auto found = std::ranges::find(names, value);
    if (found != names.end()) to = static_cast<Kind>(found - names.begin());
  }
};

// The same options as lines of the file.
struct Writer {
  std::string &out;

  void line(const char *key, const std::string &value) const { out += std::string(key) + " = " + value + "\n"; }
  void operator()(const char *key, const std::string &from) const {
    std::string one = from;
    std::ranges::replace(one, '\n', ' ');
    line(key, one);
  }
  void operator()(const char *key, bool from) const { line(key, from ? "yes" : "no"); }
  void operator()(const char *key, int from, int, int) const { line(key, std::to_string(from)); }
  void operator()(const char *key, std::uint32_t from) const { line(key, text_of(from)); }
  void operator()(const char *key, const std::optional<std::uint32_t> &from) const {
    line(key, from ? text_of(*from) : "auto");
  }
  void operator()(const char *key, const std::u32string &from) const { line(key, text_of(from)); }
  template <typename Kind>
  void operator()(const char *key, Kind from, std::span<const char *const> names) const {
    line(key, names[static_cast<std::size_t>(from)]);
  }
};

// Every option once, with its name; `Values` is const for writing.
template <typename Values, typename Visit>
void each(Values &o, const Visit &visit) {
  visit("title", o.title);
  visit("title-from", o.title_from, kTitles);
  visit("login-shell", o.login_shell);
  visit("command", o.command);
  visit("folder", o.folder);
  visit("scroll-on-output", o.scroll_on_output);
  visit("scroll-on-key", o.scroll_on_key);
  visit("scroll-bar", o.scroll_bar, kBars);
  visit("history", o.history, 0, Options::kMostHistory);
  visit("cursor", o.cursor, kShapes);
  visit("cursor-blinks", o.cursor_blinks);
  visit("copy-on-select", o.copy_on_select);
  visit("ask-before-paste", o.ask_before_paste);
  visit("font", o.font);
  visit("font-size", o.font_size, Options::kSmallest, Options::kLargest);
  visit("letter-width", o.letter_width, Options::kLeastSpace, Options::kMostSpace);
  visit("letter-height", o.letter_height, Options::kLeastSpace, Options::kMostSpace);
  visit("bold", o.bold);
  visit("ligatures", o.ligatures);
  visit("text-blinks", o.text_blinks);
  visit("ground", o.ground, kGrounds);
  visit("opacity", o.opacity, Options::kLeastOpacity, 100);
  visit("picture", o.picture);
  visit("menu-bar", o.menu_bar);
  visit("border", o.border);
  visit("maximised", o.maximised);
  visit("always-tabs", o.always_tabs);
  visit("columns", o.columns, Options::kLeastColumns, Options::kMostColumns);
  visit("rows", o.rows, Options::kLeastRows, Options::kMostRows);
  visit("colours", o.colours);
  visit("text-colour", o.text);
  visit("ground-colour", o.own_ground);
  visit("cursor-colour", o.cursor_colour);
  for (std::size_t i = 0; i < o.palette.size(); ++i) visit(("colour-" + std::to_string(i)).c_str(), o.palette[i]);
  visit("cursor-text", o.cursor_text);
  visit("selection", o.selection);
  visit("selection-text", o.selection_text);
  visit("bold-text", o.bold_text);
  visit("bright-bold", o.bright_bold);
  visit("backspace", o.backspace, kErase);
  visit("delete", o.delete_key, kErase);
  visit("wide-ambiguous", o.habits.ambiguous_wide);
  visit("join-emoji", o.habits.join_emoji);
  visit("program-links", o.habits.links);
  visit("program-images", o.habits.images);
  visit("program-clipboard", o.habits.clipboard);
  visit("word-ends", o.habits.word_ends);
  visit("middle-closes-tabs", o.middle_closes_tabs);
  visit("links-on-hover", o.links_on_hover);
  visit("hide-pointer", o.hide_pointer);
  visit("tab-beside", o.tab_beside);
  visit("bell-sounds", o.bell_sounds);
  visit("bell-flashes", o.bell_flashes);
  visit("right-click", o.right_click, kClicks);
}

}  // namespace

void Options::load() {
  nde::read_lines(nde::config_file(kFile), [this](std::string_view key, const std::string &line) {
    const std::string_view name = trimmed(key), value = trimmed(line);
    each(*this, Reader{name, value});
    if (font.empty()) font = "monospace";
    if (!name.starts_with(kKeyPrefix)) return;
    for (const ActionInfo &info : actions())
      if (name.substr(kKeyPrefix.size()) == info.name)
        shortcuts[static_cast<std::size_t>(info.action)] = nde::parse_shortcuts(value);
  });
}

bool Options::save() const {
  std::string out = "# NexoTerminal; also changed by its preferences\n";
  each(*this, Writer{out});
  // Only those that are different: others may get better keys in a later version.
  for (const ActionInfo &info : actions()) {
    const std::vector<Shortcut> &keys = shortcuts[static_cast<std::size_t>(info.action)];
    if (keys != nde::parse_shortcuts(info.keys))
      out += std::string(kKeyPrefix) + info.name + " = " + nde::text_of(keys) + "\n";
  }
  return nde::write_file(nde::config_file(kFile), out);
}

}  // namespace nexo
