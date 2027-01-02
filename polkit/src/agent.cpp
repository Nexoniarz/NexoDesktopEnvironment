// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "agent.hpp"

#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <optional>
#include <utility>

namespace nde {

namespace {

constexpr const char *kPolkit = "org.freedesktop.PolicyKit1";
constexpr const char *kAuthorityPath = "/org/freedesktop/PolicyKit1/Authority";
constexpr const char *kAuthority = "org.freedesktop.PolicyKit1.Authority";
constexpr const char *kAgent = "org.freedesktop.PolicyKit1.AuthenticationAgent";
constexpr const char *kPath = "/org/nexodesktop/PolkitAgent";
constexpr const char *kCancelled = "org.freedesktop.PolicyKit1.Error.Cancelled";
constexpr const char *kFailed = "org.freedesktop.PolicyKit1.Error.Failed";
constexpr std::size_t kMostWaiting = 16, kMostPeople = 64, kLongestMessage = 2000;

std::optional<std::string> name_of(uid_t uid) {
  const passwd *user = getpwuid(uid);
  return user && user->pw_name ? std::optional<std::string>(user->pw_name) : std::nullopt;
}

// Those of an a(sa{sv}) who are people: us first, as that is the password one knows best.
std::vector<std::string> read_people(DBusMessageIter *array) {
  std::vector<std::string> people;
  DBusMessageIter each;
  for (dbus_message_iter_recurse(array, &each);
       dbus_message_iter_get_arg_type(&each) == DBUS_TYPE_STRUCT && people.size() < kMostPeople;
       dbus_message_iter_next(&each)) {
    DBusMessageIter identity;
    dbus_message_iter_recurse(&each, &identity);
    if (read_string(&identity) != "unix-user") continue;
    dbus_message_iter_next(&identity);
    read_dict(&identity, [&people](const std::string &key, DBusMessageIter *value) {
      const auto uid = read_basic<dbus_uint32_t>(value, DBUS_TYPE_UINT32);
      if (key != "uid" || !uid) return;
      const auto name = name_of(static_cast<uid_t>(*uid));
      if (!name) return;
      if (static_cast<uid_t>(*uid) == getuid()) people.insert(people.begin(), *name);
      else people.push_back(*name);
    });
  }
  return people;
}

}  // namespace

Agent::Agent(std::string session, std::vector<std::string> places, std::function<void()> lost)
    : session_(std::move(session)), places_(std::move(places)), lost_(std::move(lost)),
      bus_(DBUS_BUS_SYSTEM, [this](DBusMessage *m) { return handle(m); }) {
  bus_.listen(std::string("type='signal',sender='") + DBUS_SERVICE_DBUS + "',interface='" + DBUS_INTERFACE_DBUS +
              "',member='NameOwnerChanged',arg0='" + kPolkit + "'");
  sign_up();
}

Agent::~Agent() { bus_.send(authority_call("UnregisterAuthenticationAgent", false)); }

Message Agent::authority_call(const char *method, bool with_language) const {
  Message m = method_call(kPolkit, kAuthorityPath, kAuthority, method);
  if (!m) return m;
  const char *kind = "unix-session", *key = "session-id", *session = session_.c_str(), *path = kPath;
  DBusMessageIter it, subject, details, entry, value;
  dbus_message_iter_init_append(m.get(), &it);
  dbus_message_iter_open_container(&it, DBUS_TYPE_STRUCT, nullptr, &subject);
  dbus_message_iter_append_basic(&subject, DBUS_TYPE_STRING, &kind);
  dbus_message_iter_open_container(&subject, DBUS_TYPE_ARRAY, "{sv}", &details);
  dbus_message_iter_open_container(&details, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
  dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &key);
  dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "s", &value);
  dbus_message_iter_append_basic(&value, DBUS_TYPE_STRING, &session);
  dbus_message_iter_close_container(&entry, &value);
  dbus_message_iter_close_container(&details, &entry);
  dbus_message_iter_close_container(&subject, &details);
  dbus_message_iter_close_container(&it, &subject);
  if (with_language) {
    const char *language = std::setlocale(LC_MESSAGES, nullptr);  // polkit translates the messages
    if (!language) language = "C";
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &language);
  }
  dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &path);
  return m;
}

void Agent::sign_up() {
  bus_.call(authority_call("RegisterAuthenticationAgent", true), [this](DBusMessage *answer) {
    if (answer) {
      polkit_ = dbus_message_get_sender(answer);
      return;
    }
    std::fputs("nexo-polkit-agent: polkit isn't there, or another program asks for passwords already\n", stderr);
    lost_();
  });
}

bool Agent::handle(DBusMessage *message) {
  if (dbus_message_is_signal(message, DBUS_INTERFACE_LOCAL, "Disconnected")) {
    lost_();
    return true;
  }
  if (dbus_message_is_signal(message, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) {
    const char *name = nullptr, *before = nullptr, *now = nullptr;
    if (!dbus_message_has_sender(message, DBUS_SERVICE_DBUS) ||
        !dbus_message_get_args(message, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before, DBUS_TYPE_STRING,
                               &now, DBUS_TYPE_INVALID) ||
        std::string_view(name) != kPolkit || polkit_.empty() || polkit_ == now)
      return true;
    // polkit has started anew, and knows neither us nor its questions.
    waiting_.clear();
    if (open_) open_->stop();
    if (*now) sign_up();
    return true;
  }
  if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_METHOD_CALL || !dbus_message_has_path(message, kPath) ||
      !dbus_message_has_interface(message, kAgent))
    return false;
  const char *sender = dbus_message_get_sender(message);
  if (!sender || polkit_ != sender) refuse(message, DBUS_ERROR_ACCESS_DENIED, "only polkit may ask");
  else if (dbus_message_has_member(message, "BeginAuthentication")) begin(message);
  else if (dbus_message_has_member(message, "CancelAuthentication")) {
    DBusMessageIter it;
    if (dbus_message_iter_init(message, &it)) cancel(read_string(&it));
    bus_.send(Message(dbus_message_new_method_return(message)));
  } else return false;
  return true;
}

void Agent::begin(DBusMessage *message) {
  DBusMessageIter it;
  if (!dbus_message_has_signature(message, "sssa{ss}sa(sa{sv})") || !dbus_message_iter_init(message, &it))
    return refuse(message, DBUS_ERROR_INVALID_ARGS, "wrong arguments");
  if (waiting_.size() >= kMostWaiting) return refuse(message, kFailed, "too many questions");
  Request request;
  dbus_message_iter_next(&it);  // the name of the action says nothing to people
  request.text = read_string(&it).substr(0, kLongestMessage);
  dbus_message_iter_next(&it);
  dbus_message_iter_next(&it);
  dbus_message_iter_next(&it);
  request.cookie = read_string(&it);
  dbus_message_iter_next(&it);
  request.people = read_people(&it);
  // The helper gets it as a line.
  if (request.cookie.empty() || request.cookie.find('\n') != std::string::npos)
    return refuse(message, DBUS_ERROR_INVALID_ARGS, "wrong cookie");
  if (request.people.empty()) return refuse(message, kFailed, "there is nobody who could allow it");
  request.message.reset(dbus_message_ref(message));
  waiting_.push_back(std::move(request));
}

void Agent::cancel(const std::string &cookie) {
  if (open_ && open_->cookie() == cookie) return open_->stop();
  std::erase_if(waiting_, [&](const Request &request) {
    if (request.cookie != cookie) return false;
    refuse(request.message.get(), kCancelled, "cancelled");
    return true;
  });
}

void Agent::refuse(DBusMessage *message, const char *name, const char *text) {
  bus_.send(Message(dbus_message_new_error(message, name, text)));
}

void Agent::work() {
  while (!waiting_.empty()) {
    const Request request = std::move(waiting_.front());
    waiting_.pop_front();
    Question question(places_, request.text, request.people, request.cookie);
    open_ = &question;
    const bool allowed = question.ask();
    open_ = nullptr;
    if (allowed) bus_.send(Message(dbus_message_new_method_return(request.message.get())));
    else refuse(request.message.get(), kCancelled, "the user has not allowed it");
  }
}

void Agent::stop() {
  waiting_.clear();
  if (open_) open_->stop();
}

}  // namespace nde
