// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What settings there are, their values, and the file they are kept in.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace nde {

class Store {
 public:
  using Value = std::variant<bool, std::uint32_t, std::string>;
  struct Setting {
    std::string name;            // on D-Bus
    std::string key;             // in the file
    Value value;
    std::uint32_t least = 0, most = 0;  // of a number; of a text: any, up to `most` bytes
    // What a text may be. Without any of these three it is the path of a file.
    std::vector<std::string> choices{};
    std::string letters{};
    bool colours = false;  // besides the choices: any as "#rrggbb"
  };
  enum class Result { Changed, Same, Unknown, Wrong, NotSaved };

  explicit Store(std::filesystem::path file);

  void load();  // what is missing or wrong in the file keeps its value
  Result set(const std::string &name, const Value &value);
  const std::vector<Setting> &all() const { return settings_; }
  const Setting *find(const std::string &name) const;
  bool on(const std::string &name) const;
  std::uint32_t number(const std::string &name) const;
  bool is_default(const std::string &name) const;
  std::string text(const std::string &name) const;

 private:
  static bool allowed(const Setting &setting, const Value &value);

  std::filesystem::path file_;
  std::vector<Setting> settings_;
  std::vector<Setting> defaults_ = settings_;
};

}  // namespace nde
