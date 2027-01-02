// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "mounts.hpp"

#ifdef NDE_HAS_GETMNTENT
#include <mntent.h>
#elif defined(NDE_HAS_GETMNTINFO)
#include <sys/param.h>
#include <sys/mount.h>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>

namespace nde {

namespace {

constexpr std::string_view kFuse = "fuse.";

std::vector<std::string> split(std::string_view text) {
  std::vector<std::string> out;
  while (!text.empty()) {
    const auto end = text.find(',');
    if (end != 0) out.emplace_back(text.substr(0, end));
    if (end == std::string_view::npos) break;
    text.remove_prefix(end + 1);
  }
  return out;
}

bool is_below(std::string_view place, std::string_view folder) { return !folder.empty() && place.size() > folder.size() && place.starts_with(folder) && place[folder.size()] == '/'; }

template <std::size_t N>
bool is_one_of(std::string_view type, const std::array<std::string_view, N> &names) {
  return std::ranges::find(names, short_type(type)) != names.end();
}

}  // namespace

std::vector<Mount> read_mounts() {
  std::vector<Mount> out;
#ifdef NDE_HAS_GETMNTENT
  struct Close {
    void operator()(FILE *file) const { endmntent(file); }
  };
  const std::unique_ptr<FILE, Close> file(setmntent("/proc/self/mounts", "re"));
  if (!file) return out;
  constexpr std::size_t kLongest = 16 * 1024;  // of a line; overlays have long ones
  std::vector<char> buffer(kLongest);
  for (mntent entry{}; getmntent_r(file.get(), &entry, buffer.data(), static_cast<int>(buffer.size()));)
    out.push_back({entry.mnt_fsname, entry.mnt_dir, entry.mnt_type, split(entry.mnt_opts)});
#elif defined(NDE_HAS_GETMNTINFO)
#ifdef __NetBSD__
  struct statvfs *all = nullptr;
#else
  struct statfs *all = nullptr;
#endif
  const int count = getmntinfo(&all, MNT_NOWAIT);
  for (int i = 0; i < count; ++i) out.push_back({all[i].f_mntfromname, all[i].f_mntonname, all[i].f_fstypename, {}});
#endif
  return out;
}

std::string short_type(std::string_view type) {
  if (type.starts_with(kFuse)) type.remove_prefix(kFuse.size());
  return std::string(type);
}

bool is_encrypted_type(std::string_view type) {
  constexpr std::array<std::string_view, 5> kTypes{"gocryptfs", "cryfs", "encfs", "securefs", "cryptomator"};
  return is_one_of(type, kTypes);
}

bool is_far_type(std::string_view type) {
  constexpr std::array<std::string_view, 8> kTypes{"sshfs", "rclone", "davfs", "s3fs", "curlftpfs", "google-drive-ocamlfuse", "onedriver", "smbnetfs"};
  return is_one_of(type, kTypes);
}

std::vector<Mount> folders_of_people(const std::vector<Mount> &all, uid_t user, const std::filesystem::path &runtime) {
  std::vector<Mount> out;
  const std::string own = "user_id=" + std::to_string(user), run = runtime.string();
  for (const Mount &mount : all) {
    if (!mount.type.starts_with(kFuse)) continue;
    if (!mount.options.empty() && std::ranges::find(mount.options, own) == mount.options.end()) continue;
    // Portals and gvfs; and AppImages, each of which mounts itself.
    if (is_below(mount.place, run) || is_below(mount.place, "/run/user") || mount.place.find("/.mount_") != std::string::npos) continue;
    constexpr std::array<std::string_view, 7> kPrograms{"portal", "gvfsd-fuse", "revokefs-fuse", "snapfuse", "squashfuse", "squashfuse_ll", "dwarfs"};
    if (is_one_of(mount.type, kPrograms)) continue;
    std::erase_if(out, [&mount](const Mount &before) { return before.place == mount.place; });  // the last one is what is seen
    out.push_back(mount);
  }
  return out;
}

}  // namespace nde
