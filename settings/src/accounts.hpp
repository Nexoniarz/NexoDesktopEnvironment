// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The people who can log in here. AccountsService knows and changes them, and
// has the system ask for an administrator's password where that is needed.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "objects.hpp"

namespace nexo {

struct Account {
  std::string path;  // of its object on the bus
  std::int64_t id = -1;
  std::string name, shown;
  std::string picture;  // a file, or ""
  bool administrator = false;
};

class Accounts {
 public:
  explicit Accounts(std::function<void()> changed);

  bool available() const { return !owner_.empty(); }
  std::vector<Account> all() const;  // by their names, without those of the system
  std::optional<Account> with_id(std::int64_t id) const;

  // Each may wait for a password. `done` hears whether the system has done it.
  using Done = std::function<void(bool worked)>;
  void set_shown(const Account &account, const std::string &shown, Done done);
  void set_picture(const Account &account, const std::string &file, Done done);  // "": none
  void set_administrator(const Account &account, bool on, Done done);
  void set_password(const std::string &path, const std::string &hash, Done done);
  // `done` gets the new object, or "".
  void add(const std::string &name, const std::string &shown, bool administrator, std::function<void(const std::string &path)> done);
  void remove(const Account &account, bool files, Done done);

 private:
  bool handle(DBusMessage *message);
  void load();
  void read(const std::string &path);
  void ask(const std::string &path, const char *method, const std::function<bool(DBusMessage *)> &fill, Done done);

  std::function<void()> changed_;
  std::map<std::string, nde::Properties> users_;
  std::string owner_;  // the service's unique name; signals of others don't count
  std::unique_ptr<nde::DBus> bus_;
};

}  // namespace nexo
