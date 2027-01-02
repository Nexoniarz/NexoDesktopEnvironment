// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "accounts.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "text.hpp"

namespace nexo {

namespace {

constexpr const char *kService = "org.freedesktop.Accounts", *kPath = "/org/freedesktop/Accounts";
constexpr const char *kUser = "org.freedesktop.Accounts.User", *kProperties = "org.freedesktop.DBus.Properties";
constexpr int kPatienceMs = 5 * 60 * 1000;  // somebody may have to be fetched for the password
constexpr std::size_t kMostUsers = 1000;
constexpr dbus_int32_t kStandard = 0, kAdministrator = 1;

// libdbus ends the process over text that isn't UTF-8.
bool add_text(DBusMessage *message, const std::string &text) {
  const char *plain = text.c_str();
  return dbus_validate_utf8(plain, nullptr) && dbus_message_append_args(message, DBUS_TYPE_STRING, &plain, DBUS_TYPE_INVALID);
}
bool add_number(DBusMessage *message, dbus_int32_t number) {
  return dbus_message_append_args(message, DBUS_TYPE_INT32, &number, DBUS_TYPE_INVALID);
}

}  // namespace

Accounts::Accounts(std::function<void()> changed) : changed_(std::move(changed)) {
  try {
    bus_ = std::make_unique<nde::DBus>(DBUS_BUS_SYSTEM, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;  // a computer without a system bus has no such service
  }
  bus_->listen("type='signal',sender='" + std::string(kService) + "'");
  bus_->listen("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" + std::string(kService) + "'");
  load();
}

void Accounts::load() {
  // The bus starts the service for this if it has to.
  bus_->call(nde::method_call(kService, kPath, kService, "ListCachedUsers"), [this](DBusMessage *answer) {
    users_.clear();
    owner_.clear();
    DBusMessageIter it;
    if (answer && dbus_message_iter_init(answer, &it)) {
      const char *sender = dbus_message_get_sender(answer);
      owner_ = sender ? sender : "";
      const nde::Value paths = nde::read_value(&it);
      if (const auto *list = std::get_if<std::vector<std::string>>(&paths))
        for (const std::string &path : *list) read(path);
    }
    changed_();
  });
}

void Accounts::read(const std::string &path) {
  if (users_.size() >= kMostUsers) return;
  nde::Message question = nde::method_call(kService, path, kProperties, "GetAll");
  if (question) dbus_message_append_args(question.get(), DBUS_TYPE_STRING, &kUser, DBUS_TYPE_INVALID);
  bus_->call(std::move(question), [this, path](DBusMessage *answer) {
    DBusMessageIter it;
    if (!answer || !dbus_message_iter_init(answer, &it)) return;
    nde::Properties &into = users_[path];
    into.clear();
    nde::read_dict(&it, [&into](const std::string &name, DBusMessageIter *value) { into[name] = nde::read_value(value); });
    changed_();
  });
}

bool Accounts::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, "org.freedesktop.DBus", "NameOwnerChanged") && dbus_message_has_sender(message, "org.freedesktop.DBus")) {
    const char *name = nullptr, *before = nullptr, *after = nullptr;
    if (!dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before, DBUS_TYPE_STRING, &after, DBUS_TYPE_INVALID))
      return true;
    // It ends by itself when nobody needs it, and what it has said is still true then.
    if (*after && owner_ != after) load();
    return true;
  }
  const char *sender = dbus_message_get_sender(message), *path = dbus_message_get_path(message);
  if (!sender || !path || owner_ != sender) return false;
  DBusMessageIter it;
  const bool has_path = dbus_message_iter_init(message, &it);
  if (dbus_message_is_signal(message, kService, "UserAdded") && has_path) {
    read(nde::read_string(&it));
  } else if (dbus_message_is_signal(message, kService, "UserDeleted") && has_path) {
    users_.erase(nde::read_string(&it));
    changed_();
  } else if (dbus_message_is_signal(message, kUser, "Changed") || dbus_message_is_signal(message, kProperties, "PropertiesChanged")) {
    if (users_.contains(path)) read(path);
  } else {
    return false;
  }
  return true;
}

std::vector<Account> Accounts::all() const {
  std::vector<Account> out;
  for (const auto &[path, p] : users_) {
    if (nde::get<bool>(p, "SystemAccount")) continue;
    Account one{.path = path, .id = nde::get<std::int64_t>(p, "Uid", -1), .name = nde::get<std::string>(p, "UserName"),
                .shown = nde::get<std::string>(p, "RealName"), .picture = nde::get<std::string>(p, "IconFile"),
                .administrator = nde::get<std::int64_t>(p, "AccountType") == kAdministrator};
    if (one.id < 0 || one.name.empty()) continue;
    if (one.shown.empty()) one.shown = one.name;
    out.push_back(std::move(one));
  }
  std::ranges::sort(out, [](const Account &a, const Account &b) {
    return std::pair(nde::plain(a.shown), a.id) < std::pair(nde::plain(b.shown), b.id);
  });
  return out;
}

std::optional<Account> Accounts::with_id(std::int64_t id) const {
  for (Account &one : all())
    if (one.id == id) return std::move(one);
  return std::nullopt;
}

void Accounts::ask(const std::string &path, const char *method, const std::function<bool(DBusMessage *)> &fill, Done done) {
  nde::Message message = nde::method_call(kService, path, path == kPath ? kService : kUser, method);
  if (!message || !fill(message.get())) return done(false);
  bus_->call(std::move(message), [done = std::move(done)](DBusMessage *answer) { done(answer != nullptr); }, kPatienceMs);
}

void Accounts::set_shown(const Account &account, const std::string &shown, Done done) {
  ask(account.path, "SetRealName", [&](DBusMessage *m) { return add_text(m, shown); }, std::move(done));
}

void Accounts::set_picture(const Account &account, const std::string &file, Done done) {
  ask(account.path, "SetIconFile", [&](DBusMessage *m) { return add_text(m, file); }, std::move(done));
}

void Accounts::set_administrator(const Account &account, bool on, Done done) {
  ask(account.path, "SetAccountType", [&](DBusMessage *m) { return add_number(m, on ? kAdministrator : kStandard); }, std::move(done));
}

void Accounts::set_password(const std::string &path, const std::string &hash, Done done) {
  const std::string no_hint;  // everybody could read it
  ask(path, "SetPassword", [&](DBusMessage *m) { return add_text(m, hash) && add_text(m, no_hint); }, std::move(done));
}

void Accounts::add(const std::string &name, const std::string &shown, bool administrator, std::function<void(const std::string &path)> done) {
  nde::Message message = nde::method_call(kService, kPath, kService, "CreateUser");
  if (!message || !add_text(message.get(), name) || !add_text(message.get(), shown) || !add_number(message.get(), administrator ? kAdministrator : kStandard))
    return done({});
  bus_->call(std::move(message), [done = std::move(done)](DBusMessage *answer) {
    DBusMessageIter it;
    done(answer && dbus_message_iter_init(answer, &it) ? nde::read_string(&it) : std::string());
  }, kPatienceMs);
}

void Accounts::remove(const Account &account, bool files, Done done) {
  ask(kPath, "DeleteUser", [&](DBusMessage *m) {
    const dbus_int64_t id = account.id;
    const dbus_bool_t with_files = files;
    return dbus_message_append_args(m, DBUS_TYPE_INT64, &id, DBUS_TYPE_BOOLEAN, &with_files, DBUS_TYPE_INVALID) != FALSE;
  }, std::move(done));
}

}  // namespace nexo
