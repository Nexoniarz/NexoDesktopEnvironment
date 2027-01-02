// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "players.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "file_work.hpp"
#include "objects.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr const char *kPrefix = "org.mpris.MediaPlayer2.";
constexpr const char *kPath = "/org/mpris/MediaPlayer2";
constexpr const char *kRoot = "org.mpris.MediaPlayer2";
constexpr const char *kPlayer = "org.mpris.MediaPlayer2.Player";
constexpr const char *kProperties = "org.freedesktop.DBus.Properties";
constexpr const char *kBus = "org.freedesktop.DBus";
constexpr const char *kBusPath = "/org/freedesktop/DBus";
// It stands for the others, which are there themselves.
constexpr const char *kProxy = "org.mpris.MediaPlayer2.playerctld";

bool is_player(const std::string &name) { return name.starts_with(kPrefix) && name != kProxy; }

// A web page can give its music a title of any length, and measuring that would take forever.
std::string short_text(std::string text) {
  constexpr std::size_t kMost = 300;
  constexpr unsigned kMask = 0xC0, kInside = 0x80;
  if (text.size() > kMost) {
    std::size_t end = kMost;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & kMask) == kInside) --end;
    text.resize(end);
  }
  return printable(text);
}

std::string joined(const std::vector<std::string> &names) {
  constexpr std::size_t kMost = 5;
  std::string out;
  for (std::size_t i = 0; i < std::min(names.size(), kMost); ++i) out += (i == 0 ? "" : ", ") + names[i];
  return short_text(std::move(out));
}

Message all_properties(const std::string &bus, const char *interface) {
  Message m = method_call(bus, kPath, kProperties, "GetAll");
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID);
  return m;
}

// Values of the answer to all_properties().
void read_all(DBusMessage *answer, const std::function<void(const std::string &, DBusMessageIter *)> &each) {
  DBusMessageIter it;
  if (!answer || !dbus_message_has_signature(answer, "a{sv}") || !dbus_message_iter_init(answer, &it)) return;
  read_dict(&it, each);
}

}  // namespace

std::chrono::microseconds Player::position(Clock::time_point now) const {
  auto where = at;
  if (playing) where += std::chrono::duration_cast<std::chrono::microseconds>((now - since) * rate);
  where = std::max(where, std::chrono::microseconds(0));
  return length.count() > 0 ? std::min(where, length) : where;
}

Players::Players(std::function<void()> changed) : changed_(std::move(changed)) {
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *m) { return handle(m); });
  } catch (const std::runtime_error &) {
    return;  // no players then
  }
  const std::string from_players = std::string("type='signal',path='") + kPath + "',interface='";
  bus_->listen(std::string("type='signal',sender='") + kBus + "',member='NameOwnerChanged',arg0namespace='" + kRoot + "'");
  bus_->listen(from_players + kProperties + "',member='PropertiesChanged',arg0='" + kPlayer + "'");
  bus_->listen(from_players + kPlayer + "',member='Seeked'");
  look();
}

Players::~Players() = default;

void Players::look() {
  bus_->call(method_call(kBus, kBusPath, kBus, "ListNames"), [this](DBusMessage *answer) {
    looked_ = true;
    DBusMessageIter it, list;
    if (answer && dbus_message_has_signature(answer, "as") && dbus_message_iter_init(answer, &it)) {
      std::vector<std::string> names;
      for (dbus_message_iter_recurse(&it, &list); dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING; dbus_message_iter_next(&list))
        if (std::string name = read_string(&list); is_player(name) && !find(name)) names.push_back(std::move(name));
      for (const std::string &name : names) load(name);
    }
    loaded();
  });
}

Player *Players::find(const std::string &bus) {
  const auto it = std::ranges::find(all_, bus, &Player::bus);
  return it == all_.end() ? nullptr : &*it;
}

void Players::load(const std::string &bus) {
  Player *player = find(bus);
  if (!player) {
    all_.emplace_back().bus = bus;
    player = &all_.back();
    bus_->call(all_properties(bus, kRoot), [this, bus](DBusMessage *answer) { named(bus, answer); });
  }
  if (player->loading) {
    player->again = true;
    return;
  }
  player->loading = true;
  bus_->call(all_properties(bus, kPlayer), [this, bus](DBusMessage *answer) {
    Player *now = find(bus);
    if (!now) return;  // it has ended
    now->loading = false;
    take(*now, answer);
    if (std::exchange(now->again, false)) load(bus);
    loaded();
    changed_();
  });
}

void Players::named(const std::string &bus, DBusMessage *answer) {
  Player *player = find(bus);
  if (!player) return;
  read_all(answer, [player](const std::string &name, DBusMessageIter *value) {
    if (name == "Identity") player->name = short_text(read_string(value));
    else if (name == "DesktopEntry") player->entry = short_text(read_string(value));
  });
  changed_();
}

void Players::take(Player &player, DBusMessage *answer) {
  if (!answer) return;  // it stays as it was
  if (const char *sender = dbus_message_get_sender(answer)) player.owner = sender;
  Player now;  // what it doesn't tell any more isn't so any more
  read_all(answer, [&now](const std::string &name, DBusMessageIter *value) {
    const auto yes = [value] { return read_basic<dbus_bool_t>(value, DBUS_TYPE_BOOLEAN).value_or(0) != 0; };
    if (name == "PlaybackStatus") {
      const std::string status = read_string(value);
      now.playing = status == "Playing";
      now.stopped = !now.playing && status != "Paused";
    } else if (name == "Rate") {
      const double rate = read_basic<double>(value, DBUS_TYPE_DOUBLE).value_or(1);
      constexpr double kFastest = 100;
      now.rate = std::isfinite(rate) ? std::clamp(rate, -kFastest, kFastest) : 1;
    } else if (name == "Position") {
      now.at = std::chrono::microseconds(read_basic<dbus_int64_t>(value, DBUS_TYPE_INT64).value_or(0));
    } else if (name == "CanSeek") {
      now.can_seek = yes();
    } else if (name == "CanPlay" || name == "CanPause") {
      now.can_play = now.can_play || yes();
    } else if (name == "CanGoNext") {
      now.can_next = yes();
    } else if (name == "CanGoPrevious") {
      now.can_previous = yes();
    } else if (name == "Metadata" && dbus_message_iter_get_arg_type(value) == DBUS_TYPE_ARRAY) {
      Properties about;
      read_dict(value, [&about](const std::string &key, DBusMessageIter *what) { about[key] = read_value(what); });
      now.title = short_text(get<std::string>(about, "xesam:title"));
      now.album = short_text(get<std::string>(about, "xesam:album"));
      now.artist = joined(get<std::vector<std::string>>(about, "xesam:artist"));
      now.track = get<std::string>(about, "mpris:trackid");
      now.length = std::chrono::microseconds(std::max<std::int64_t>(get<std::int64_t>(about, "mpris:length"), 0));
      // Those on the net stay there: nobody has asked us to fetch something.
      if (const auto files = files_from_addresses(get<std::string>(about, "mpris:artUrl")); !files.empty()) now.cover = files.front();
    }
  });
  now.since = Player::Clock::now();
  now.bus = std::move(player.bus);
  now.name = std::move(player.name);
  now.entry = std::move(player.entry);
  now.owner = std::move(player.owner);
  now.again = player.again;
  player = std::move(now);
}

// What was to be told waits for the last of them.
void Players::loaded() {
  if (waiting_.empty() || !looked_ || std::ranges::any_of(all_, &Player::loading)) return;
  tell(std::exchange(waiting_, {}));
}

bool Players::handle(DBusMessage *m) {
  if (dbus_message_is_signal(m, kBus, "NameOwnerChanged")) {
    const char *name = nullptr, *before = nullptr, *after = nullptr;
    if (!dbus_message_has_sender(m, kBus) ||
        !dbus_message_get_args(m, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &before, DBUS_TYPE_STRING, &after, DBUS_TYPE_INVALID) ||
        !is_player(name))
      return false;
    const std::string bus = name;
    std::erase_if(all_, [&bus](const Player &p) { return p.bus == bus; });
    if (*after) load(bus);
    else changed_();
    return true;
  }
  const char *sender = dbus_message_get_sender(m);
  if (!sender) return false;
  const auto player = std::ranges::find(all_, sender, &Player::owner);
  if (player == all_.end()) return false;
  if (dbus_message_is_signal(m, kProperties, "PropertiesChanged")) {
    // All of it: where it is now isn't told with the rest.
    load(std::string(player->bus));
    return true;
  }
  if (!dbus_message_is_signal(m, kPlayer, "Seeked")) return false;
  dbus_int64_t to = 0;
  if (!dbus_message_get_args(m, nullptr, DBUS_TYPE_INT64, &to, DBUS_TYPE_INVALID)) return false;
  player->at = std::chrono::microseconds(to);
  player->since = Player::Clock::now();
  changed_();
  return true;
}

const Player *Players::current() const {
  const auto good = [this](auto &&is_so) -> const Player * {
    const auto last = std::ranges::find(all_, last_, &Player::bus);
    if (last != all_.end() && is_so(*last)) return &*last;
    const auto it = std::ranges::find_if(all_, is_so);
    return it == all_.end() ? nullptr : &*it;
  };
  if (const Player *player = good([](const Player &p) { return p.playing; })) return player;
  if (const Player *player = good([](const Player &p) { return !p.stopped; })) return player;
  return good([](const Player &) { return true; });
}

void Players::tell(const std::string &method) {
  if (!bus_) return;
  if (!looked_ || std::ranges::any_of(all_, &Player::loading)) {
    waiting_ = method;
    return;
  }
  const Player *player = current();
  if (!player) return;
  last_ = player->bus;
  bus_->send(method_call(player->bus, kPath, kPlayer, method.c_str()));
}

void Players::seek(std::chrono::microseconds to) {
  const Player *now = current();
  Player *player = now ? find(now->bus) : nullptr;
  if (!player || !player->seekable()) return;
  to = std::clamp(to, std::chrono::microseconds(0), player->length);
  last_ = player->bus;
  const bool named = dbus_validate_path(player->track.c_str(), nullptr) != 0;
  Message m = method_call(player->bus, kPath, kPlayer, named ? "SetPosition" : "Seek");
  if (!m) return;
  const dbus_int64_t where = named ? to.count() : (to - player->position()).count();
  const char *track = player->track.c_str();
  // Without a good name of the piece it can only be told how far to go from here.
  if (named) dbus_message_append_args(m.get(), DBUS_TYPE_OBJECT_PATH, &track, DBUS_TYPE_INT64, &where, DBUS_TYPE_INVALID);
  else dbus_message_append_args(m.get(), DBUS_TYPE_INT64, &where, DBUS_TYPE_INVALID);
  bus_->send(std::move(m));
  player->at = to;  // until it says itself where it is
  player->since = Player::Clock::now();
}

void Players::raise() {
  if (const Player *player = current()) bus_->send(method_call(player->bus, kPath, kRoot, "Raise"));
}

std::string play_time(std::chrono::microseconds time) {
  constexpr std::int64_t kSixty = 60, kLongest = 1000 * kSixty * kSixty;
  const std::int64_t all = std::clamp<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(time).count(), 0, kLongest);
  const int seconds = static_cast<int>(all % kSixty), minutes = static_cast<int>(all / kSixty % kSixty), hours = static_cast<int>(all / kSixty / kSixty);
  char text[32];
  const int length = hours > 0 ? std::snprintf(text, sizeof text, "%d:%02d:%02d", hours, minutes, seconds)
                               : std::snprintf(text, sizeof text, "%d:%02d", minutes, seconds);
  return length > 0 ? std::string(text) : std::string();
}

}  // namespace nde
