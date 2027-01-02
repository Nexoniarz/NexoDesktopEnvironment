// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Lines in the configuration of other programs that are ours for a while. What
// was there before is written down first, and comes back afterwards, so another
// desktop finds everything as it has left it.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nde {

// "[group]" and "key=value", as Qt and KDE have it. Everything else stays.
std::optional<std::string> ini_value(std::string_view text, std::string_view group, std::string_view key);
// nullopt takes the line out, and its group when nothing is left in it.
std::string with_ini_value(const std::string &text, const std::string &group, const std::string &key,
                           const std::optional<std::string> &value);

void each_ini_line(const std::string &text, const std::function<void(const std::string &group, const std::string &key,
                                                                     const std::string &value)> &found);

// Our own part at the end of a file that is the user's otherwise. An empty
// `part` takes it out, and the file is as it was, to the letter.
std::string with_own_part(const std::string &text, const std::string &part);

class Borrowed {
 public:
  struct Line {
    std::string file;  // inside the folder
    std::string group, key, value;
  };
  Borrowed(std::filesystem::path folder, std::filesystem::path journal);

  // From now on exactly these lines are ours; the others go back. A line that
  // somebody else has changed since isn't put back. False: something couldn't
  // be written.
  bool hold(const std::vector<Line> &lines);
  bool give_back() { return hold({}); }

 private:
  struct Loan : Line {
    std::optional<std::string> before;
  };
  std::vector<Loan> read_journal() const;
  bool write_journal(const std::vector<Loan> &loans) const;

  std::filesystem::path folder_, journal_;
};

}  // namespace nde
