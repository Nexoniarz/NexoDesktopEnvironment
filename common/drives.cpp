// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "drives.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "i18n.hpp"
#include "sizes.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr const char *kService = "org.freedesktop.UDisks2";
constexpr const char *kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char *kFiles = "org.freedesktop.UDisks2.Filesystem";
constexpr const char *kEncrypted = "org.freedesktop.UDisks2.Encrypted";
constexpr const char *kDrive = "org.freedesktop.UDisks2.Drive";
constexpr const char *kTable = "org.freedesktop.UDisks2.PartitionTable";
constexpr const char *kPartition = "org.freedesktop.UDisks2.Partition";
constexpr int kPatience = 60 * 1000;  // milliseconds: old disks start slowly, and are written to the end

Message drive_call(const std::string &id, const char *interface, const char *method, const char *text = nullptr) {
  Message m = method_call(kService, id, interface, method);
  if (!m) return m;
  DBusMessageIter it, options;
  dbus_message_iter_init_append(m.get(), &it);
  if (text) dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &text);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &options);
  dbus_message_iter_close_container(&it, &options);
  return m;
}

// UDisks says "/" for no object.
bool is_object(const std::string &path) { return path.size() > 1; }

// What was mounted for the user, and not for the system.
bool is_for_users(const std::string &place) {
  const char *home = std::getenv("HOME");
  if (home && *home == '/' && place.starts_with(std::string(home) + "/")) return true;
  return place.starts_with("/run/media/") || place.starts_with("/media/") || place.starts_with("/mnt");
}

}  // namespace

Drives::Drives(std::function<void()> changed)
    : changed_(std::move(changed)),
      tree_(kService, "/org/freedesktop/UDisks2", {.changed = [this] { changed_(); }, .now = {}}, true) {}

std::string drive_name(const Drive &drive) {
  // TRANSLATORS: a disk without a name, such as "Disk, 16.0 GiB"
  return drive.name.empty() ? nde::format(_("Disk, %s"), size_text(drive.size)) : printable(drive.name);
}

std::string Drives::container_of(const std::string &id) const {
  const Properties *block = tree_.find(id, kBlock);
  const std::string around = block ? get<std::string>(*block, "CryptoBackingDevice") : std::string();
  return is_object(around) ? around : std::string();
}

// A stick with nothing on it that is known: new, damaged, or of another system. Without a word
// about it the user would think that it isn't seen at all.
bool Drives::is_puzzling(const std::string &path, const Properties &block) const {
  const Properties *hardware = tree_.find(get<std::string>(block, "Drive"), kDrive), *partition = tree_.find(path, kPartition);
  if (!hardware || !(get<bool>(*hardware, "Removable") || get<bool>(*hardware, "Ejectable"))) return false;
  if (tree_.find(path, kTable) || (partition && get<bool>(*partition, "IsContainer"))) return false;  // its parts tell
  return get<std::string>(block, "IdUsage").empty() && get<std::int64_t>(block, "Size") > 0;  // 0: a reader without a card
}

std::vector<Drive> Drives::all(bool with_system) const {
  std::vector<Drive> out;
  for (const auto &[path, interfaces] : tree_.all()) {
    const Properties *block = tree_.find(path, kBlock), *files = tree_.find(path, kFiles), *encrypted = tree_.find(path, kEncrypted);
    if (!block || (!with_system && get<bool>(*block, "HintIgnore"))) continue;
    const bool unreadable = !files && !encrypted;
    if (unreadable && !is_puzzling(path, *block)) continue;
    // An open one is there as the file system inside.
    if (encrypted && !files && is_object(get<std::string>(*encrypted, "CleartextDevice"))) continue;
    const std::string container = container_of(path);
    // The hardware and the hints are those of what is around it.
    const Properties *outer = container.empty() ? block : tree_.find(container, kBlock);
    if (!outer) outer = block;
    Drive drive;
    drive.id = path;
    drive.uuid = get<std::string>(*outer, "IdUUID");  // the same whether it is locked or not
    drive.name = get<std::string>(*block, "IdLabel");
    if (drive.name.empty()) drive.name = get<std::string>(*outer, "IdLabel");
    drive.size = static_cast<std::uint64_t>(std::max<std::int64_t>(get<std::int64_t>(*block, "Size"), 0));
    drive.unreadable = unreadable;
    drive.locked = !files && !unreadable;
    drive.encrypted = drive.locked || !container.empty();
    drive.type = get<std::string>(*block, "IdType");
    drive.device = get<std::string>(*block, "PreferredDevice").c_str();  // up to the NUL that UDisks adds
    if (files) drive.places = get<std::vector<std::string>>(*files, "MountPoints");
    if (!drive.places.empty()) drive.place = drive.places.front();
    if (const Properties *hardware = tree_.find(get<std::string>(*outer, "Drive"), kDrive)) {
      drive.removable = get<bool>(*hardware, "Removable") || get<bool>(*hardware, "Ejectable");
      drive.model = get<std::string>(*hardware, "Model");
    }
    drive.external = drive.removable || !get<bool>(*outer, "HintSystem");
    // The system's own parts, such as its root and the one for starting it. Another disk
    // in the computer has the same hint, but nothing of the system is mounted from there.
    if (!with_system && get<bool>(*outer, "HintSystem") && !drive.removable && !drive.place.empty() && !is_for_users(drive.place)) continue;
    out.push_back(std::move(drive));
  }
  std::ranges::sort(out, {}, [](const Drive &d) { return std::pair(d.name, d.id); });
  return out;
}

void Drives::mount(const std::string &id, std::function<void(const std::string &)> done) {
  if (!tree_.bus()) return done({});
  tree_.bus()->call(drive_call(id, kFiles, "Mount"), [done = std::move(done)](DBusMessage *answer) {
    DBusMessageIter it;
    done(answer && dbus_message_iter_init(answer, &it) ? read_string(&it) : std::string());
  }, kPatience);
}

void Drives::unlock(const std::string &id, const std::string &passphrase, std::function<void(const std::string &)> done) {
  if (!tree_.bus()) return done({});
  tree_.bus()->call(drive_call(id, kEncrypted, "Unlock", passphrase.c_str()), [done = std::move(done)](DBusMessage *answer) {
    DBusMessageIter it;
    const bool worked = answer && dbus_message_iter_init(answer, &it);
    const Value inside = worked ? read_value(&it) : Value();
    const auto *path = std::get_if<std::string>(&inside);
    done(path ? *path : std::string());
  }, kPatience);
}

void Drives::unmount(const std::string &id, std::function<void(bool)> done) {
  if (!tree_.bus()) return done(false);
  tree_.bus()->call(drive_call(id, kFiles, "Unmount"),
                    [this, done = std::move(done), container = container_of(id)](DBusMessage *answer) {
                      if (!answer || container.empty()) return done(answer != nullptr);
                      tree_.bus()->call(drive_call(container, kEncrypted, "Lock"),
                                        [done](DBusMessage *locked) { done(locked != nullptr); }, kPatience);
                    }, kPatience);
}

}  // namespace nde
