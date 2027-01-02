// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "open_drive.hpp"

#include <NTK/N_Secret_Input.H>
#include <NTK/n_ask.H>

#include <algorithm>
#include <optional>
#include <utility>

#include "form.hpp"
#include "i18n.hpp"
#include "secret.hpp"
#include "text.hpp"

namespace nde {

namespace {

using Done = std::function<void(const std::string &place)>;

std::optional<std::string> ask_passphrase(const Drive &drive, const char *program, bool again) {
  Form form(_("Unlock a disk"), program);
  form.add_text(drive_name(drive));
  form.add_hint(again ? _("That didn't open it. Is the passphrase right?") : _("This disk is encrypted."));
  auto *field = form.add<N_Secret_Input>(_("Passphrase"));
  field->take_focus();
  const bool accepted = form.run(_("Unlock"), [field] { return field->size() > 0; });
  std::string passphrase = accepted ? field->value() : "";
  field->value("");
  return accepted ? std::optional(std::move(passphrase)) : std::nullopt;
}

void mount(Drives &drives, const std::string &id, Done done) {
  drives.mount(id, [&drives, id, done = std::move(done)](const std::string &place) {
    if (!place.empty()) return done(place);
    // Somebody else may have been faster, such as a program that mounts all there is.
    const auto all = drives.all();
    const auto it = std::ranges::find(all, id, &Drive::id);
    if (it != all.end() && !it->place.empty()) return done(it->place);
    n_alert("%s", _("This disk can't be mounted."));
    done({});
  });
}

void unlock(Drives &drives, const Drive &drive, const char *program, Done done, bool again) {
  auto passphrase = ask_passphrase(drive, program, again);
  if (!passphrase) return done({});
  drives.unlock(drive.id, *passphrase, [&drives, drive, program, done = std::move(done)](const std::string &inside) {
    if (inside.empty()) unlock(drives, drive, program, done, true);
    else mount(drives, inside, done);
  });
  wipe(*passphrase);
}

}  // namespace

void open_drive(Drives &drives, const Drive &drive, const char *program, Done done) {
  if (drive.unreadable) {
    n_alert("%s", _("No file system was found on this disk. It may be empty, damaged, or from another system. A program for disks can look at it or format it, which deletes everything on it."));
    return done({});
  }
  if (!drive.place.empty()) return done(drive.place);
  if (drive.locked) return unlock(drives, drive, program, std::move(done), false);
  mount(drives, drive.id, std::move(done));
}

}  // namespace nde
