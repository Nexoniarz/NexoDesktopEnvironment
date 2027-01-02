// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Disks and sticks that the user can mount, through UDisks, and folders that
// were mounted with a program, such as encrypted ones of gocryptfs. Without
// UDisks there are only the latter.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "command.hpp"
#include "mounts.hpp"
#include "objects.hpp"

namespace nde {

struct Drive {
  std::string id;     // the object of its file system, or of what is encrypted while it is locked
  std::string uuid;   // stays the same when it is plugged in again; may be empty
  std::string name;   // empty when it has none; then the size says more
  std::string model;  // of the hardware, such as "WDC WD10EALS"; may be empty
  std::uint64_t size = 0;
  std::string place;  // where it is mounted, or empty
  std::vector<std::string> places;  // all of them
  std::string type;    // of its file system, such as "btrfs"
  std::string device;  // such as "/dev/sda1"
  bool removable = false;
  bool external = false;  // it can be plugged in and out, as large ones in a case too
  bool encrypted = false;
  bool locked = false;  // encrypted, and nobody has given its passphrase yet
  bool unreadable = false;  // plugged in, but no file system was found there
  bool folder = false;      // no disk: a folder that was mounted, from the one that `device` names
  bool far = false;         // the files are on another computer, and asking about them may take long
};

// What there is to know about a disk beyond its files. What isn't known is empty.
struct DriveDetails {
  std::string vendor, model, serial, revision;
  std::string bus;  // "usb", "nvme", "ata", "sdio"
  std::uint64_t size = 0;  // of the whole hardware
  std::optional<bool> turns;  // a hard disk, and not a solid one
  int rounds = 0;             // in a minute
  std::optional<bool> healthy;
  std::optional<int> celsius;
  std::optional<std::int64_t> hours;  // that it has been running
  std::string uuid, encryption, table;  // of the file system; "crypto_LUKS"; "gpt"
  int partition = 0;
  bool read_only = false;
};

std::string drive_name(const Drive &drive);  // to show: its own, or how large it is

class Drives {
 public:
  explicit Drives(std::function<void()> changed);
  ~Drives();
  Drives(const Drives &) = delete;
  Drives &operator=(const Drives &) = delete;

  bool available() const { return tree_.available(); }
  DriveDetails details(const std::string &id) const;
  std::vector<Drive> all(bool with_system = false) const;  // by name; those of the system aren't for opening
  // `done` gets where it is now, or nothing if it didn't work.
  void mount(const std::string &id, std::function<void(const std::string &place)> done);
  // `done` gets the object of the file system that is in there, or nothing.
  void unlock(const std::string &id, const std::string &passphrase, std::function<void(const std::string &inside)> done);
  // What is encrypted is locked again as well.
  void unmount(const std::string &id, std::function<void(bool worked)> done);

 private:
  bool is_puzzling(const std::string &path, const Properties &block) const;
  std::string container_of(const std::string &id) const;  // what is encrypted around it, or nothing

  void leave(const std::string &place, std::function<void(bool worked)> done);
  void look();  // whether a folder was mounted or unmounted
  static void on_look(void *self);

  std::function<void()> changed_;
  std::vector<Mount> folders_;
  std::unique_ptr<Command> leaving_;
  ObjectTree tree_;
};

}  // namespace nde
