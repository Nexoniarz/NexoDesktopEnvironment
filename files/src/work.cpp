// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "work.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <system_error>

#include "file_work.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr mode_t kAccess = 0777;  // of a copy: who may do what, but no set-user-ID

class File {
 public:
  explicit File(int fd) : fd_(fd) {}
  ~File() {
    if (fd_ >= 0) close(fd_);
  }
  File(const File &) = delete;
  File &operator=(const File &) = delete;
  int get() const { return fd_; }
  bool ok() const { return fd_ >= 0; }
  int finish() { return close(std::exchange(fd_, -1)) == 0 ? 0 : errno; }  // a full disk may show only now

 private:
  int fd_;
};

bool is_there(const fs::path &file) {
  struct stat info {};
  return lstat(file.c_str(), &info) == 0;
}

// The times of the copy are those of the original. Not vital: some disks can't.
std::array<timespec, 2> times_of(const struct stat &info) {
#ifdef __APPLE__
  return {info.st_atimespec, info.st_mtimespec};
#else
  return {info.st_atim, info.st_mtim};
#endif
}

class Worker {
 public:
  Worker(const Work &work, Progress &progress) : work_(work), progress_(progress) {}

  Outcome run() {
    if (work_.kind == Work::Kind::Copy || work_.kind == Work::Kind::Move) {
      std::uint64_t all = 0;
      for (const fs::path &file : work_.files) all += measure(file, progress_.stop).bytes;
      progress_.all = std::max<std::uint64_t>(all, 1);
    }
    if (work_.kind == Work::Kind::Undo || work_.kind == Work::Kind::Redo) go_through_changes();
    else for (const fs::path &file : work_.files) {
      if (stopped()) break;
      progress_.now(file.filename().string());
      if (const int error = one(file)) out_.failed.emplace_back(file, error);
    }
    out_.stopped = stopped();
    return std::move(out_);
  }

 private:
  bool stopped() const { return progress_.stop; }

  int one(const fs::path &file) {
    switch (work_.kind) {
      case Work::Kind::Copy: return transfer(file, false);
      case Work::Kind::Move: return transfer(file, true);
      case Work::Kind::Trash: return throw_away(file);
      case Work::Kind::Restore: return restore(file);
      case Work::Kind::Delete: return remove(file);
      case Work::Kind::Undo: case Work::Kind::Redo: break;  // not file by file
    }
    return EINVAL;
  }

  int throw_away(const fs::path &file) {
    fs::path where;
    if (const int error = nde::move_to_trash(file, work_.data_home, &where)) return error;
    out_.changes.push_back({Change::Kind::Trashed, file, where});
    return 0;
  }

  void go_through_changes() {
    std::vector<Change> changes = work_.changes;
    const bool undo = work_.kind == Work::Kind::Undo;
    if (undo) std::ranges::reverse(changes);  // the last one first
    for (Change &change : changes) {
      if (stopped()) break;
      progress_.now(change.from.filename().string());
      const int error = undo ? take_back(change) : do_again(change);
      if (error) out_.failed.emplace_back(change.from, error);
      else out_.changes.push_back(change);
    }
    if (undo) std::ranges::reverse(out_.changes);
  }

  int take_back(Change &change) {
    switch (change.kind) {
      case Change::Kind::Moved: return put_at(change.to, change.from);
      case Change::Kind::Trashed: return restore(change.to);
      case Change::Kind::Made: return nde::move_to_trash(change.from, work_.data_home, &change.to);
    }
    return EINVAL;
  }

  int do_again(Change &change) {
    switch (change.kind) {
      case Change::Kind::Moved: return put_at(change.from, change.to);
      case Change::Kind::Trashed: return nde::move_to_trash(change.from, work_.data_home, &change.to);
      case Change::Kind::Made: return restore(change.to);
    }
    return EINVAL;
  }

  // Moves a file to a certain place, also on another disk.
  int put_at(const fs::path &file, const fs::path &target) {
    if (!is_there(file)) return ENOENT;
    if (is_there(target)) return EEXIST;
    std::error_code error;
    fs::create_directories(target.parent_path(), error);
    if (error) return error.value();
    if (const int failed = move(file, target)) return failed;
    if (!stopped()) out_.made.push_back(target);
    return stopped() ? ECANCELED : 0;
  }

  int restore(const fs::path &file) {
    const fs::path original = nde::original_place(file);
    if (!original.is_absolute()) return ENOENT;
    std::error_code error;
    fs::create_directories(original.parent_path(), error);
    if (error) return error.value();
    if (is_there(original)) return EEXIST;
    if (rename(file.c_str(), original.c_str()) != 0) return errno;
    unlink(nde::trash_note(file).c_str());  // without its file it means nothing
    out_.made.push_back(original);
    return 0;
  }

  int remove(const fs::path &file) {
    std::error_code error;
    fs::remove_all(file, error);  // doesn't follow links
    if (error) return error.value();
    if (nde::is_in_trash(file)) unlink(nde::trash_note(file).c_str());
    return 0;
  }

  // Whether `file` is `folder` or somewhere in it.
  static bool is_in(const fs::path &file, const fs::path &folder) {
    std::error_code error;
    const fs::path inner = fs::weakly_canonical(file, error), outer = fs::weakly_canonical(folder, error);
    return std::mismatch(outer.begin(), outer.end(), inner.begin(), inner.end()).first == outer.end();
  }

  int transfer(const fs::path &file, bool move) {
    std::string name = file.filename().string();
    if (name.empty()) return EINVAL;  // the root
    std::error_code error;
    const bool same_folder = fs::equivalent(file.parent_path(), work_.folder, error) && !error;
    if (move && same_folder) return 0;
    struct stat info {};
    if (lstat(file.c_str(), &info) != 0) return errno;
    if (S_ISDIR(info.st_mode) && is_in(work_.folder, file)) return EINVAL;  // it would never end
    fs::path target = work_.folder / name;
    if (is_there(target)) {
      if (same_folder || work_.clash == Clash::KeepBoth) {
        name = nde::free_name(work_.folder, name);
        if (name.empty()) return EEXIST;
        target = work_.folder / name;
      } else if (work_.clash == Clash::Skip) {
        return 0;
      } else {
        if (is_in(file, target)) return EINVAL;  // it would throw away what is to be moved
        if (const int failed = throw_away(target)) return failed;
      }
    }
    const std::size_t failures = out_.failed.size();
    if (const int failed = move ? this->move(file, target) : copy_all(file, target)) return failed;
    if (stopped()) return 0;
    out_.made.push_back(target);
    // What was moved only in part is a copy.
    const bool moved = move && out_.failed.size() == failures;
    out_.changes.push_back({moved ? Change::Kind::Moved : Change::Kind::Made, moved ? file : target, moved ? target : fs::path()});
    return 0;
  }

  // Nothing is left of a copy that was stopped.
  int copy_all(const fs::path &file, const fs::path &target) {
    const int failed = copy(file, target);
    std::error_code error;
    if (stopped()) fs::remove_all(target, error);
    return stopped() ? 0 : failed;
  }

  int move(const fs::path &file, const fs::path &target) {
    if (rename(file.c_str(), target.c_str()) == 0) return 0;
    if (errno != EXDEV) return errno;
    keep_safe_ = true;
    const std::size_t failures = out_.failed.size();
    if (const int failed = copy_all(file, target)) return failed;
    if (stopped() || out_.failed.size() != failures) return 0;  // the original stays if something is missing
    std::error_code error;
    fs::remove_all(file, error);
    return error.value();
  }

  // Parts of a folder that can't be copied are told about on their own.
  int copy(const fs::path &from, const fs::path &to) {
    struct stat info {};
    if (lstat(from.c_str(), &info) != 0) return errno;
    if (S_ISDIR(info.st_mode)) return copy_folder(from, to, info);
    if (S_ISREG(info.st_mode)) return copy_file(from, to);
    if (S_ISLNK(info.st_mode)) {
      std::error_code error;
      const fs::path target = fs::read_symlink(from, error);
      if (error) return error.value();
      return symlink(target.c_str(), to.c_str()) == 0 ? 0 : errno;
    }
    if (S_ISFIFO(info.st_mode)) return mkfifo(to.c_str(), info.st_mode & kAccess) == 0 ? 0 : errno;
    return ENOTSUP;  // sockets and devices belong to programs
  }

  int copy_folder(const fs::path &from, const fs::path &to, const struct stat &info) {
    constexpr mode_t kOnlyOurs = 0700;  // until it is complete; and it has to be writable
    if (mkdir(to.c_str(), kOnlyOurs) != 0) return errno;
    std::error_code error;
    for (fs::directory_iterator it(from, error); !error && it != fs::directory_iterator() && !stopped();
         it.increment(error))
      if (const int failed = copy(it->path(), to / it->path().filename())) out_.failed.emplace_back(it->path(), failed);
    if (error) out_.failed.emplace_back(from, error.value());
    const auto times = times_of(info);
    if (chmod(to.c_str(), info.st_mode & kAccess) != 0) return errno;
    static_cast<void>(utimensat(AT_FDCWD, to.c_str(), times.data(), 0));
    return 0;
  }

  int copy_file(const fs::path &from, const fs::path &to) {
    if (!work_.in_parts) return copy_bytes_of(from, to);
    const fs::path part = to.string() + ".part";
    if (const int error = copy_bytes_of(from, part)) return error;
    int error = stopped() ? ECANCELED : is_there(to) ? EEXIST : 0;
    if (!error && rename(part.c_str(), to.c_str()) != 0) error = errno;
    if (error) unlink(part.c_str());
    return stopped() ? 0 : error;
  }

  int copy_bytes_of(const fs::path &from, const fs::path &to) {
    progress_.now(from.filename().string());
    // Without waiting, should it have become a pipe since we looked.
    const File in(open(from.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!in.ok()) return errno;
    struct stat info {};
    if (fstat(in.get(), &info) != 0) return errno;
    if (!S_ISREG(info.st_mode)) return ENOTSUP;
    File out(open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (!out.ok()) return errno;
    int error = copy_bytes(in.get(), out.get());
    if (!error && fchmod(out.get(), info.st_mode & kAccess) != 0 && errno != EPERM && errno != ENOTSUP) error = errno;
    const auto times = times_of(info);
    if (!error) static_cast<void>(futimens(out.get(), times.data()));
    if (!error && keep_safe_ && fsync(out.get()) != 0) error = errno;  // the original goes next
    if (!error && work_.verify && !stopped()) error = compare(in.get(), out.get(), to);
    if (const int late = out.finish(); !error) error = late;
    if (error) unlink(to.c_str());
    return error;
  }

  // Reads the copy from the disk itself, where the system lets us, and not
  // from what it remembers of it. EIO if it is another one.
  int compare(int in, int out, const fs::path &copy) {
    if (fsync(out) != 0) return errno;
#ifdef POSIX_FADV_DONTNEED
    static_cast<void>(posix_fadvise(out, 0, 0, POSIX_FADV_DONTNEED));
#endif
    const File again(open(copy.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (!again.ok()) return errno;
    if (lseek(in, 0, SEEK_SET) != 0) return errno;
    std::vector<char> other(kPart);
    buffer_.resize(kPart);
    while (!stopped()) {
      const ssize_t a = read_whole(in, buffer_), b = read_whole(again.get(), other);
      if (a < 0 || b < 0) return errno;
      if (a != b || !std::equal(buffer_.begin(), buffer_.begin() + a, other.begin())) return EIO;
      if (a == 0) return 0;
    }
    return 0;
  }

  // As much as there is room for; less only at the end of the file. -1 and errno.
  static ssize_t read_whole(int fd, std::vector<char> &room) {
    std::size_t have = 0;
    while (have < room.size()) {
      const ssize_t got = read(fd, room.data() + have, room.size() - have);
      if (got < 0 && errno == EINTR) continue;
      if (got < 0) return -1;
      if (got == 0) break;
      have += static_cast<std::size_t>(got);
    }
    return static_cast<ssize_t>(have);
  }

  int copy_bytes(int in, int out) {
    buffer_.resize(kPart);
    while (!stopped()) {
      const ssize_t got = read(in, buffer_.data(), buffer_.size());
      if (got < 0 && errno == EINTR) continue;
      if (got < 0) return errno;
      if (got == 0) return 0;
      for (ssize_t written = 0; written < got;) {
        const ssize_t n = write(out, buffer_.data() + written, static_cast<std::size_t>(got - written));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return errno;
        written += n;
      }
      progress_.done += static_cast<std::uint64_t>(got);
    }
    return 0;  // transfer() clears up
  }

  static constexpr std::size_t kPart = 1024 * 1024;  // read at once

  const Work &work_;
  Progress &progress_;
  Outcome out_;
  std::vector<char> buffer_;
  bool keep_safe_ = false;
};

}  // namespace

Outcome do_work(const Work &work, Progress &progress) { return Worker(work, progress).run(); }

std::vector<fs::path> clashes(const Work &work) {
  std::vector<fs::path> out;
  if (work.kind != Work::Kind::Copy && work.kind != Work::Kind::Move) return out;
  std::error_code error;
  for (const fs::path &file : work.files)
    if (is_there(work.folder / file.filename()) && !fs::equivalent(file.parent_path(), work.folder, error))
      out.push_back(file);
  return out;
}

TreeSize measure(const fs::path &file, const std::atomic<bool> &stop) {
  TreeSize out;
  struct stat info {};
  if (lstat(file.c_str(), &info) != 0) return out;
  ++out.files;
  if (S_ISREG(info.st_mode)) out.bytes += static_cast<std::uint64_t>(info.st_size);
  if (!S_ISDIR(info.st_mode)) return out;
  std::error_code error;
  constexpr auto kSkip = fs::directory_options::skip_permission_denied;
  for (fs::recursive_directory_iterator it(file, kSkip, error);
       !error && it != fs::recursive_directory_iterator() && !stop; it.increment(error)) {
    ++out.files;
    if (lstat(it->path().c_str(), &info) == 0 && S_ISREG(info.st_mode))
      out.bytes += static_cast<std::uint64_t>(info.st_size);
  }
  return out;
}

}  // namespace nexo
