// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "properties.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Check_Button.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Task.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <system_error>
#include <utility>

#include "facts.hpp"
#include "file_work.hpp"
#include "file_view.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "open_with.hpp"
#include "shared.hpp"
#include "system_info.hpp"
#include "text.hpp"
#include "work.hpp"

namespace nexo {

namespace {

namespace fs = std::filesystem;

constexpr int kWidth = 500, kEdge = 16, kKey = 36;

std::string access_text(mode_t mode) {  // "rwxr-xr--"
  std::string out;
  constexpr std::string_view kLetters = "rwx";
  for (int bit = 8; bit >= 0; --bit) out += (mode >> bit & 1U) != 0 ? kLetters[static_cast<std::size_t>(8 - bit) % 3] : '-';
  return out;
}

std::string owner_text(const struct stat &info) {
  const passwd *user = getpwuid(info.st_uid);
  const std::string name = user ? user->pw_name : std::to_string(info.st_uid);
  const group *all = getgrgid(info.st_gid);
  return name + ", " + (all ? all->gr_name : std::to_string(info.st_gid));
}

class Properties : public N_Double_Window {
 public:
  Properties(std::vector<Item> items, Shared &shared)
      : N_Double_Window(kWidth, 100), items_(std::move(items)), shared_(shared), types_(shared.types) {
    copy_label(items_.size() == 1 ? nde::printable(items_[0].name).c_str() : _("Properties"));
    xclass("nexo-files");
    end();
    callback([](N_Widget *window, void *) { Ntk::delete_widget(window); });
    task_ = N_Task::run(
        [files = items_, stop = stop_] {
          TreeSize all;
          for (const Item &item : files) {
            const TreeSize one = measure(item.path, *stop);
            all.bytes += one.bytes;
            all.files += one.files;
          }
          return all;
        },
        [this](TreeSize size) {
          size_ = size;
          known_ = true;
          fill();
        },
        this);
    fill();
  }
  ~Properties() override {
    Ntk::remove_timeout(on_fill, this);
    *stop_ = true;
    task_.cancel();
  }
  Properties(const Properties &) = delete;
  Properties &operator=(const Properties &) = delete;

 private:
  std::string size_text() const {
    if (!known_) return _("Counting…");
    const std::string size = bytes_text(size_.bytes);
    if (items_.size() == 1 && !items_[0].folder) return size;
    return size + " (" + things_text(size_.files) + ")";
  }

  void fill() {
    clear();
    begin();
    nde::Facts facts;
    struct stat info {};
    const bool one = items_.size() == 1, there = one && lstat(items_[0].path.c_str(), &info) == 0;
    if (one) {
      const Item &item = items_[0];
      facts.emplace_back(_("Name"), item.name);
      facts.emplace_back(_("Type"), kind_text(item, types_));
      facts.emplace_back(_("Folder"), item.path.parent_path().string());
      std::error_code error;
      if (item.link) facts.emplace_back(_("Leads to"), fs::read_symlink(item.path, error).string());
    }
    facts.emplace_back(_("Size"), size_text());
    if (there) {
      facts.emplace_back(_("Changed"), time_text(static_cast<std::int64_t>(info.st_mtime)));
      facts.emplace_back(_("Owner"), owner_text(info));
      if (!S_ISLNK(info.st_mode)) facts.emplace_back(_("Access"), access_text(info.st_mode));
    }
    int below = kEdge;
    below += nde::add_facts(kEdge, below, kWidth - 2 * kEdge, facts) + kEdge;
    if (there && !items_[0].folder && !nde::is_in_trash(items_[0].path)) below += add_program(below) + kEdge;
    if (there && S_ISREG(info.st_mode) && info.st_uid == geteuid()) {
      auto *run = new N_Check_Button(kEdge, below, kWidth - 2 * kEdge, kKey);
      run->copy_label(_("May be run as a program"));
      run->value((info.st_mode & S_IXUSR) != 0);
      run->on([this, run, mode = info.st_mode] { set_runnable(run->value() != 0, mode); });
      below += kKey + kEdge;
    }
    end();
    nde::fit_contents(*this, below, 0);
    redraw();
  }

  // Which program opens it, and a key to choose another one. Returns its height.
  int add_program(int below) {
    constexpr int kChange = 130;
    const std::string &type = items_[0].type;
    const nde::App *app = nde::app_for_type(type, shared_.fresh_apps());
    auto *text = new N_Box(kEdge, below, kWidth - 3 * kEdge - kChange, kKey);
    text->copy_label((app ? nde::format(_("Opens with: %s"), nde::printable(app->name)) : std::string(_("No program opens it yet"))).c_str());
    text->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
    auto *change = new N_Button(kWidth - kEdge - kChange, below, kChange, kKey);
    change->copy_label(_("Change…"));
    change->on([this, type] {
      if (nde::choose_program(shared_.fresh_apps(), types_, {.type = type, .files = {}, .without = {}, .program = "nexo-files"}, true))
        Ntk::add_timeout(0, on_fill, this);  // not while its key is being pressed
    });
    return kKey;
  }

  void set_runnable(bool on, mode_t mode) {
    constexpr mode_t kAccess = 07777, kRun = 0111;
    // Whoever may read it may run it then.
    const mode_t now = on ? mode | (mode & 0444) >> 2 : mode & ~kRun;
    if (chmod(items_[0].path.c_str(), now & kAccess) != 0)
      n_alert(_("That didn't work with %s: %s"), nde::printable(items_[0].name).c_str(), std::strerror(errno));
    Ntk::add_timeout(0, on_fill, this);  // not while its key is being pressed
  }
  static void on_fill(void *self) { static_cast<Properties *>(self)->fill(); }

  std::vector<Item> items_;
  Shared &shared_;
  const nde::MimeTypes &types_;
  TreeSize size_;
  bool known_ = false;
  std::shared_ptr<std::atomic<bool>> stop_ = std::make_shared<std::atomic<bool>>(false);
  N_Task task_;
};

}  // namespace

void show_properties(const std::vector<Item> &items, Shared &shared) {
  if (items.empty()) return;
  N_Group::current(nullptr);
  (new Properties(items, shared))->show();
}

}  // namespace nexo
