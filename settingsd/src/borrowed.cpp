// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "borrowed.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <system_error>
#include <utility>

#include "lines.hpp"

namespace nde {

namespace fs = std::filesystem;

namespace {

std::string_view trimmed(std::string_view text) {
  const auto start = text.find_first_not_of(" \t\r");
  if (start == std::string_view::npos) return {};
  return text.substr(start, text.find_last_not_of(" \t\r") - start + 1);
}

// Where things are, as offsets in the text; `end` is after the line break.
struct Found {
  std::size_t group_start = std::string::npos, group_end = std::string::npos;  // its lines, without empty ones at the end
  std::size_t line_start = std::string::npos, line_end = std::string::npos;
  std::string_view value;
  std::size_t others = 0;  // lines in the group besides this one
};

Found find_line(std::string_view text, std::string_view group, std::string_view key) {
  Found out;
  bool inside = false;
  const std::string heading = "[" + std::string(group) + "]";
  for (std::size_t at = 0; at < text.size();) {
    const auto next = std::min(text.find('\n', at), text.size() - 1) + 1;
    const std::string_view line = trimmed(text.substr(at, next - at - (text[next - 1] == '\n' ? 1 : 0)));
    if (line.starts_with('[')) {
      if (out.group_start != std::string::npos && inside) break;
      inside = line == heading;
      if (inside) {
        out.group_start = at;
        out.group_end = next;
      }
    } else if (inside && !line.empty()) {
      out.group_end = next;
      const auto equals = line.find('=');
      if (out.line_start == std::string::npos && equals != std::string_view::npos && trimmed(line.substr(0, equals)) == key) {
        out.line_start = at;
        out.line_end = next;
        out.value = trimmed(line.substr(equals + 1));
      } else {
        ++out.others;
      }
    }
    at = next;
  }
  return out;
}

std::string read_all(const fs::path &file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

std::optional<std::string> ini_value(std::string_view text, std::string_view group, std::string_view key) {
  const Found f = find_line(text, group, key);
  if (f.line_start == std::string::npos) return std::nullopt;
  return std::string(f.value);
}

std::string with_ini_value(const std::string &text, const std::string &group, const std::string &key,
                           const std::optional<std::string> &value) {
  const Found f = find_line(text, group, key);
  std::string out = text;
  if (!value) {
    if (f.line_start == std::string::npos) return out;
    if (f.others > 0) return out.erase(f.line_start, f.line_end - f.line_start);
    // The group was made for this line, with an empty line before it.
    out.erase(f.group_start, f.group_end - f.group_start);
    if (f.group_start >= 2 && out.compare(f.group_start - 2, 2, "\n\n") == 0) out.erase(f.group_start - 1, 1);
    return out == "\n" ? std::string() : out;
  }
  const std::string line = key + "=" + *value + "\n";
  if (f.line_start != std::string::npos) return out.replace(f.line_start, f.line_end - f.line_start, line);
  if (f.group_start != std::string::npos) {
    const bool open = out[f.group_end - 1] != '\n';
    return out.insert(f.group_end, (open ? "\n" : "") + line);
  }
  if (!out.empty() && !out.ends_with('\n')) out += "\n";
  if (!out.empty()) out += "\n";
  return out + "[" + group + "]\n" + line;
}

void each_ini_line(const std::string &text, const std::function<void(const std::string &, const std::string &,
                                                                     const std::string &)> &found) {
  std::string group;
  for (std::size_t at = 0; at < text.size();) {
    const auto next = std::min(text.find('\n', at), text.size());
    const std::string_view line = trimmed(std::string_view(text).substr(at, next - at));
    const auto equals = line.find('=');
    if (line.starts_with('[') && line.ends_with(']')) group = line.substr(1, line.size() - 2);
    else if (equals != std::string_view::npos)
      found(group, std::string(trimmed(line.substr(0, equals))), std::string(trimmed(line.substr(equals + 1))));
    at = next + 1;
  }
}

std::string with_own_part(const std::string &text, const std::string &part) {
  // The line break before it is ours as well.
  static const std::string kBegin = "\n/* NDE begin: written by nexo-settingsd, it goes when the session ends */\n", kEnd = "/* NDE end */\n";
  std::string out = text;
  for (std::size_t at = 0; (at = out.find(kBegin, at)) != std::string::npos;) {
    const auto end = out.find(kEnd, at);
    if (end == std::string::npos) break;  // cut off by somebody: who knows where it ended
    out.erase(at, end + kEnd.size() - at);
  }
  return part.empty() ? out : out + kBegin + part + (part.ends_with('\n') ? "" : "\n") + kEnd;
}

Borrowed::Borrowed(fs::path folder, fs::path journal) : folder_(std::move(folder)), journal_(std::move(journal)) {}

// A loan in a line: file, group, key, our value, "+" or "-", the value before.
// Only the last one is not ours, and may have tabs of its own.
std::vector<Borrowed::Loan> Borrowed::read_journal() const {
  std::vector<Loan> out;
  std::ifstream in(journal_, std::ios::binary);
  for (std::string line; std::getline(in, line);) {
    std::vector<std::string> parts;
    std::size_t at = 0;
    constexpr std::size_t kParts = 6;
    while (parts.size() + 1 < kParts) {
      const auto tab = line.find('\t', at);
      if (tab == std::string::npos) break;
      parts.push_back(line.substr(at, tab - at));
      at = tab + 1;
    }
    if (parts.size() + 1 != kParts || fs::path(parts[0]).is_absolute() || parts[0].find("..") != std::string::npos) continue;
    Loan loan;
    loan.file = parts[0];
    loan.group = parts[1];
    loan.key = parts[2];
    loan.value = parts[3];
    if (parts[4] == "+") loan.before = line.substr(at);
    out.push_back(std::move(loan));
  }
  return out;
}

bool Borrowed::write_journal(const std::vector<Loan> &loans) const {
  if (loans.empty()) {
    std::error_code error;
    fs::remove(journal_, error);
    return !error;
  }
  std::string text;
  for (const Loan &l : loans)
    text += l.file + "\t" + l.group + "\t" + l.key + "\t" + l.value + "\t" + (l.before ? "+\t" + *l.before : "-\t") + "\n";
  return write_file(journal_, text);
}

bool Borrowed::hold(const std::vector<Line> &lines) {
  std::map<std::string, std::string> before, after;
  const auto open = [&](const std::string &name) {
    if (after.contains(name)) return true;
    // One that is made by something else, such as a link into a read-only store,
    // isn't for us to replace.
    std::error_code error;
    if (fs::is_symlink(folder_ / name, error)) return false;
    after[name] = before[name] = read_all(folder_ / name);
    return true;
  };
  const auto same = [](const Line &a, const Line &b) { return a.file == b.file && a.group == b.group && a.key == b.key; };
  std::vector<Loan> old = read_journal(), loans;
  for (const Loan &loan : old) {
    if (std::ranges::any_of(lines, [&](const Line &l) { return same(l, loan); }) || !open(loan.file)) continue;
    std::string &text = after[loan.file];
    if (ini_value(text, loan.group, loan.key) == loan.value) text = with_ini_value(text, loan.group, loan.key, loan.before);
  }
  for (const Line &line : lines) {
    if (!open(line.file)) continue;
    std::string &text = after[line.file];
    Loan loan{line, ini_value(text, line.group, line.key)};
    const auto it = std::ranges::find_if(old, [&](const Loan &l) { return same(l, line); });
    if (it != old.end() && loan.before == it->value) loan.before = it->before;
    text = with_ini_value(text, line.group, line.key, line.value);
    loans.push_back(std::move(loan));
  }
  // The journal goes first when lines become ours, and last when all go back:
  // whenever we are interrupted, nothing of the user's is lost.
  if (!loans.empty() && !write_journal(loans)) return false;
  bool ok = true;
  for (const auto &[name, text] : after) {
    if (text == before[name]) continue;
    if (text.empty()) {  // there was none before us
      std::error_code error;
      fs::remove(folder_ / name, error);
      ok = !error && ok;
    } else {
      ok = write_file(folder_ / name, text) && ok;
    }
  }
  return loans.empty() && ok ? write_journal(loans) : ok;
}

}  // namespace nde
