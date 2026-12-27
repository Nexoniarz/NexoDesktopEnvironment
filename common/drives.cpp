// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "drives.hpp"

#include <algorithm>
#include <utility>

namespace nde {

namespace {

constexpr const char *kService = "org.freedesktop.UDisks2";
constexpr const char *kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char *kFiles = "org.freedesktop.UDisks2.Filesystem";
constexpr const char *kDrive = "org.freedesktop.UDisks2.Drive";
constexpr int kPatience = 60 * 1000;  // milliseconds: old disks start slowly, and are written to the end

Message filesystem_call(const std::string &id, const char *method) {
  Message m = method_call(kService, id, kFiles, method);
  if (!m) return m;
  DBusMessageIter it, options;
  dbus_message_iter_init_append(m.get(), &it);
  dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &options);
  dbus_message_iter_close_container(&it, &options);
  return m;
}

}  // namespace

Drives::Drives(std::function<void()> changed)
    : changed_(std::move(changed)),
      tree_(kService, "/org/freedesktop/UDisks2", {.changed = [this] { changed_(); }, .now = {}}) {}

std::vector<Drive> Drives::all() const {
  std::vector<Drive> out;
  for (const auto &[path, interfaces] : tree_.all()) {
    const Properties *block = tree_.find(path, kBlock), *files = tree_.find(path, kFiles);
    if (!block || !files || get<bool>(*block, "HintIgnore")) continue;
    Drive drive;
    drive.id = path;
    drive.name = get<std::string>(*block, "IdLabel");
    drive.size = static_cast<std::uint64_t>(std::max<std::int64_t>(get<std::int64_t>(*block, "Size"), 0));
    const auto places = get<std::vector<std::string>>(*files, "MountPoints");
    if (!places.empty()) drive.place = places.front();
    if (const Properties *hardware = tree_.find(get<std::string>(*block, "Drive"), kDrive)) {
      drive.removable = get<bool>(*hardware, "Removable") || get<bool>(*hardware, "Ejectable");
      drive.model = get<std::string>(*hardware, "Model");
    }
    // The system's own parts, such as its root and the one for starting it.
    if (get<bool>(*block, "HintSystem") && !drive.removable && !drive.place.starts_with("/run/media/") &&
        !drive.place.starts_with("/media/") && !drive.place.starts_with("/mnt"))
      continue;
    out.push_back(std::move(drive));
  }
  std::ranges::sort(out, {}, [](const Drive &d) { return std::pair(d.name, d.id); });
  return out;
}

void Drives::mount(const std::string &id, std::function<void(const std::string &)> done) {
  if (!tree_.bus()) return done({});
  tree_.bus()->call(filesystem_call(id, "Mount"), [done = std::move(done)](DBusMessage *answer) {
    DBusMessageIter it;
    done(answer && dbus_message_iter_init(answer, &it) ? read_string(&it) : std::string());
  }, kPatience);
}

void Drives::unmount(const std::string &id, std::function<void(bool)> done) {
  if (!tree_.bus()) return done(false);
  tree_.bus()->call(filesystem_call(id, "Unmount"),
                    [done = std::move(done)](DBusMessage *answer) { done(answer != nullptr); }, kPatience);
}

}  // namespace nde
