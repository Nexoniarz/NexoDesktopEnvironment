// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "properties.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Check_Button.H>
#include <NTK/N_Double_Window.H>
#include <NTK/N_Input.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Task.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

#include "command.hpp"
#include "details.hpp"
#include "facts.hpp"
#include "file_work.hpp"
#include "file_view.hpp"
#include "fit.hpp"
#include "i18n.hpp"
#include "open_with.hpp"
#include "shared.hpp"
#include "sizes.hpp"
#include "system_info.hpp"
#include "text.hpp"

namespace nexo {

namespace {

namespace fs = std::filesystem;

constexpr int kWidth = 560, kEdge = 16, kKey = 36;

// What one of the three kinds of people may do, by its three bits.
std::string may_text(unsigned bits, bool folder) {
  const bool read = (bits & 4U) != 0, write = (bits & 2U) != 0, run = (bits & 1U) != 0;
  if (folder) {
    if (read && write && run) return _("See and change what is in it");
    if (read && run) return _("Only see what is in it");
    if (run) return _("Only open things whose name they know");
    return read || write ? _("Almost nothing") : _("Nothing");
  }
  if (read && write) return run ? _("Read, change and run it") : _("Read and change it");
  if (read) return run ? _("Read and run it") : _("Only read it");
  return write ? _("Only change it") : run ? _("Only run it") : _("Nothing");
}

std::string access_text(mode_t mode) {  // "rwxr-xr-- (754)"
  std::string out;
  constexpr std::string_view kLetters = "rwx";
  for (int bit = 8; bit >= 0; --bit) out += (mode >> bit & 1U) != 0 ? kLetters[static_cast<std::size_t>(8 - bit) % 3] : '-';
  std::array<char, 8> octal{};
  std::snprintf(octal.data(), octal.size(), "%03o", static_cast<unsigned>(mode & 07777));
  return out + " (" + octal.data() + ")";
}

std::string user_name(uid_t id) {
  const passwd *user = getpwuid(id);
  return user ? user->pw_name : std::to_string(id);
}
std::string group_name(gid_t id) {
  const group *all = getgrgid(id);
  return all ? all->gr_name : std::to_string(id);
}

std::string exactly(std::uint64_t bytes) {  // "3.4 MB (3,412,345 bytes)"
  const std::string about = bytes_text(bytes), all = nde::format(ngettext("%s byte", "%s bytes", static_cast<unsigned long>(bytes)), nde::grouped(bytes));
  return about + " (" + all + ")";
}

class Properties : public N_Double_Window {
 public:
  Properties(std::vector<Item> items, Shared &shared)
      : N_Double_Window(kWidth, 100), items_(std::move(items)), shared_(shared), types_(shared.types) {
    copy_label(items_.size() == 1 ? nde::printable(items_[0].name).c_str() : _("Properties"));
    xclass("nexo-files");
    end();
    callback([](N_Widget *window, void *) { Ntk::delete_widget(window); });
    std::vector<fs::path> files;
    for (const Item &item : items_) files.push_back(item.path);
    counting_ = N_Task::run([files, stop = stop_] { return look_through(files, *stop); },
                            [this](TreeDetails tree) {
                              tree_ = std::move(tree);
                              fill();
                            },
                            this);
    if (one()) ask_about(items_[0]);
    fill();
  }
  ~Properties() override {
    Ntk::remove_timeout(on_fill, this);
    *stop_ = true;
    for (N_Task *task : {&counting_, &looking_, &summing_}) task->cancel();
  }
  Properties(const Properties &) = delete;
  Properties &operator=(const Properties &) = delete;

 private:
  enum class Page { General, Details, Access };

  bool one() const { return items_.size() == 1; }

  void ask_about(const Item &item) {
    looking_ = N_Task::run([file = item.path, type = item.type, stop = stop_] { return look_at(file, type, *stop); },
                           [this](FileDetails details) {
                             details_ = std::move(details);
                             fill();
                           },
                           this);
    if (!item.type.starts_with("audio/") && !item.type.starts_with("video/")) return;
    constexpr double kPatience = 15;  // seconds; a disk may have to wake up
    probe_ = std::make_unique<nde::Command>(media_command(item.path), nullptr,
                                            [this](const nde::Command::Result &result) {
                                              if (result.worked) media_ = parse_media(result.output);
                                              later();
                                            },
                                            kPatience);
  }

  void later() {  // not while one of the keys is being pressed
    Ntk::remove_timeout(on_fill, this);
    Ntk::add_timeout(0, on_fill, this);
  }
  static void on_fill(void *self) { static_cast<Properties *>(self)->fill(); }

  void fill() {
    clear();
    begin();
    below_ = kEdge;
    struct stat info {};
    const bool there = one() && lstat(items_[0].path.c_str(), &info) == 0;
    const bool whose = there && !S_ISLNK(info.st_mode);
    auto *pages = new N_Segmented(kEdge, below_, kWidth - 2 * kEdge, kKey);
    pages->add(_("General"));
    pages->add(_("Details"));
    // TRANSLATORS: who may read and change a file
    if (whose) pages->add(_("Access"));
    pages->value(static_cast<int>(page_));
    pages->on([this, pages] {
      page_ = static_cast<Page>(pages->value());
      later();
    });
    below_ += kKey + kEdge;
    switch (page_) {
      case Page::General: add_general(there ? &info : nullptr); break;
      case Page::Details: add_details(there ? &info : nullptr); break;
      case Page::Access: if (whose) add_access(info); break;
    }
    end();
    highest_ = std::max(highest_, below_);  // another page doesn't make the window jump
    nde::fit_contents(*this, highest_, 0);
    redraw();
  }

  void add_card(const nde::Facts &facts) {
    if (const int high = nde::add_facts(kEdge, below_, kWidth - 2 * kEdge, facts)) below_ += high + kEdge;
  }

  std::string inside_text() const {
    if (!tree_) return _("Counting…");
    const auto shown = [](std::uint64_t count) { return static_cast<int>(std::min<std::uint64_t>(count, 1'000'000'000)); };
    const int files = shown(tree_->files), folders = shown(tree_->folders);
    return nde::format(ngettext("%d file", "%d files", static_cast<unsigned long>(files)), files) + ", " +
           nde::format(ngettext("%d folder", "%d folders", static_cast<unsigned long>(folders)), folders);
  }

  void add_general(const struct stat *info) {
    nde::Facts facts;
    const bool inside = !one() || items_[0].folder;
    if (one()) {
      const Item &item = items_[0];
      facts.emplace_back(_("Name"), item.name);
      facts.emplace_back(_("Type"), kind_text(item, types_));
      facts.emplace_back(_("Folder"), item.path.parent_path().string());
      std::error_code error;
      if (item.link) facts.emplace_back(_("Leads to"), fs::read_symlink(item.path, error).string());
    } else {
      facts.emplace_back(_("Selected"), things_text(items_.size()));
    }
    facts.emplace_back(_("Size"), tree_ ? exactly(tree_->bytes) : _("Counting…"));
    facts.emplace_back(_("Takes on the disk"), tree_ ? bytes_text(tree_->on_disk) : _("Counting…"));
    if (inside) facts.emplace_back(one() ? _("In it") : _("With all in them"), inside_text());
    add_card(facts);
    facts.clear();
    if (info) {
      if (details_) facts.emplace_back(_("Created"), time_text(details_->created));
      facts.emplace_back(_("Changed"), time_text(static_cast<std::int64_t>(info->st_mtime)));
      facts.emplace_back(_("Last opened"), time_text(static_cast<std::int64_t>(info->st_atime)));
      add_card(facts);
    }
    if (info && !items_[0].folder && !nde::is_in_trash(items_[0].path)) below_ += add_program(below_) + kEdge;
    if (one()) add_path_key();
  }

  void add_path_key() {
    auto *copy = new N_Button(kEdge, below_, 10, kKey);
    copy->copy_label(_("Copy the path"));
    int wide = 0, high = 0;
    copy->natural_size(wide, high);
    copy->size(wide, kKey);
    copy->on([path = items_[0].path.string()] { Ntk::copy(path.data(), static_cast<int>(path.size()), 1); });
    below_ += kKey + kEdge;
  }

  void add_details(const struct stat *info) {
    if (one() && !items_[0].folder) add_file_details(info);
    else add_folder_details();
    if (!details_) return;
    nde::Facts disk;
    if (details_->disk) {
      disk.emplace_back(_("Disk"), details_->disk->source);
      disk.emplace_back(_("Mounted at"), details_->disk->place);
      disk.emplace_back(_("File system"), nde::short_type(details_->disk->type));
    }
    if (details_->room > 0) {
      disk.emplace_back(_("Free on the disk"), bytes_text(details_->free));
      disk.emplace_back(_("Size of the disk"), bytes_text(details_->room));
    }
    add_card(disk);
  }

  void add_file_details(const struct stat *info) {
    nde::Facts facts{{_("Type for programs"), items_[0].type}};  // "image/png"
    if (details_) {
      if (const auto size = details_->picture) {
        facts.emplace_back(_("Width and height"), std::to_string(size->first) + " × " + std::to_string(size->second));
        std::array<char, 32> text{};
        constexpr double kMillion = 1e6;
        std::snprintf(text.data(), text.size(), "%.1f", static_cast<double>(size->first) * size->second / kMillion);
        facts.emplace_back(_("Megapixels"), text.data());
      }
      if (details_->lines) facts.emplace_back(_("Lines"), nde::grouped(*details_->lines));
      facts.emplace_back(_("Made for processors"), details_->machine);
    }
    if (info && info->st_nlink > 1) facts.emplace_back(_("Names of the same file"), std::to_string(info->st_nlink));
    if (media_) add_media(facts);
    add_card(facts);
    if (info && S_ISREG(info->st_mode)) add_sum();
  }

  void add_media(nde::Facts &facts) const {
    facts.emplace_back(_("Title"), media_->title);
    facts.emplace_back(_("Artist"), media_->artist);
    facts.emplace_back(_("Album"), media_->album);
    facts.emplace_back(_("Date"), media_->year);
    facts.emplace_back(_("Length"), length_text(media_->seconds));
    std::array<char, 64> text{};
    if (!media_->video.empty()) {
      std::snprintf(text.data(), text.size(), "%d × %d, %.4g fps", media_->width, media_->height, media_->frames);
      facts.emplace_back(_("Picture"), std::string(text.data()) + ", " + media_->video);
    }
    if (!media_->audio.empty()) {
      constexpr double kThousand = 1000;
      std::snprintf(text.data(), text.size(), "%.4g kHz", media_->rate / kThousand);
      facts.emplace_back(_("Sound"), media_->audio + ", " + text.data() + ", " +
                                         nde::format(ngettext("%d channel", "%d channels", static_cast<unsigned long>(media_->channels)), media_->channels));
    }
    if (media_->bits > 0) facts.emplace_back(_("Data in a second"), std::to_string(media_->bits / 1000) + " kbit/s");
  }

  // To compare with what is on the page a file came from. It reads all of the file, so only when asked.
  void add_sum() {
    auto *sum = new N_Input(kEdge, below_, 10, kKey);
    sum->readonly(1);
    sum->value(sum_.c_str());
    auto *key = new N_Button(0, below_, 10, kKey);
    key->copy_label(!sum_.empty() ? _("Copy") : summing_now_ ? _("Counting…") : "SHA-256");
    key->copy_tooltip(_("A sum that is the same only for the same contents"));
    int wide = 0, high = 0;
    key->natural_size(wide, high);
    key->resize(kWidth - kEdge - wide, below_, wide, kKey);
    sum->size(kWidth - 3 * kEdge - wide, kKey);
    if (summing_now_) key->deactivate();
    key->on([this] {
      if (!sum_.empty()) return Ntk::copy(sum_.data(), static_cast<int>(sum_.size()), 1);
      summing_now_ = true;
      summing_ = N_Task::run([file = items_[0].path, stop = stop_] { return sha256_of(file, *stop); },
                             [this](std::string sum_now) {
                               summing_now_ = false;
                               sum_ = std::move(sum_now);
                               if (sum_.empty()) n_alert(_("%s can't be read."), nde::printable(items_[0].name).c_str());
                               later();
                             },
                             this);
      later();
    });
    below_ += kKey + kEdge;
  }

  void add_folder_details() {
    nde::Facts facts;
    if (!tree_) {
      facts.emplace_back(_("In it"), _("Counting…"));
      return add_card(facts);
    }
    facts.emplace_back(_("Hidden things"), nde::grouped(tree_->hidden));
    if (tree_->links > 0) facts.emplace_back(_("Links"), nde::grouped(tree_->links));
    if (tree_->unread > 0) facts.emplace_back(_("Folders you may not open"), nde::grouped(tree_->unread));
    std::string kinds;
    constexpr std::size_t kKinds = 4;
    for (const auto &[ending, count] : most_common(*tree_, kKinds)) kinds += (kinds.empty() ? "" : ", ") + ending + " " + nde::grouped(count);
    facts.emplace_back(_("Most files are"), kinds);
    const TreeDetails::Named &largest = tree_->largest, &newest = tree_->newest;
    if (!largest.path.empty()) {
      facts.emplace_back(_("Largest file"), largest.path.filename().string());
      facts.emplace_back(_("Its size"), bytes_text(largest.bytes));
      facts.emplace_back(_("Changed last"), newest.path.filename().string());
      facts.emplace_back(_("When"), time_text(newest.time));
      if (tree_->files > 1) facts.emplace_back(_("A file has on average"), bytes_text(tree_->bytes / tree_->files));
    }
    add_card(facts);
  }

  void add_access(const struct stat &info) {
    const bool folder = S_ISDIR(info.st_mode);
    add_card({{_("Owner"), user_name(info.st_uid)},
              {_("Group"), group_name(info.st_gid)},
              {_("The owner may"), may_text(info.st_mode >> 6 & 7U, folder)},
              {_("The group may"), may_text(info.st_mode >> 3 & 7U, folder)},
              {_("All others may"), may_text(info.st_mode & 7U, folder)},
              {_("In short"), access_text(info.st_mode)}});
    if (info.st_uid != geteuid() && geteuid() != 0) {
      add_card({{_("Only the owner can change this"), " "}});
      return;
    }
    constexpr int kNames = 150;
    const int wide = (kWidth - 2 * kEdge - kNames) / 3;
    const std::array who{_("The owner"), _("The group"), _("All others")};
    // TRANSLATORS: "Open": go into a folder
    const std::array what{_("Read"), _("Change"), folder ? _("Open") : _("Run")};
    for (int row = 0; row < 3; ++row) {
      auto *name = new N_Box(kEdge, below_, kNames, kKey);
      name->copy_label(who.at(static_cast<std::size_t>(row)));
      name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
      for (int column = 0; column < 3; ++column) {
        const mode_t bit = mode_t{1} << (8 - 3 * row - column);
        auto *may = new N_Check_Button(kEdge + kNames + column * wide, below_, wide, kKey);
        may->copy_label(what.at(static_cast<std::size_t>(column)));
        may->value((info.st_mode & bit) != 0);
        may->on([this, may, bit, mode = info.st_mode] { set_access(may->value() != 0 ? mode | bit : mode & ~bit); });
      }
      below_ += kKey;
    }
    below_ += kEdge;
    if (!S_ISREG(info.st_mode)) return;
    auto *run = new N_Check_Button(kEdge, below_, kWidth - 2 * kEdge, kKey);
    run->copy_label(_("May be run as a program"));
    run->value((info.st_mode & S_IXUSR) != 0);
    run->on([this, run, mode = info.st_mode] {
      constexpr mode_t kRead = 0444, kRun = 0111;
      set_access(run->value() != 0 ? mode | (mode & kRead) >> 2 : mode & ~kRun);  // whoever may read it may run it then
    });
    below_ += kKey + kEdge;
  }

  void set_access(mode_t mode) {
    constexpr mode_t kAccess = 07777;
    if (chmod(items_[0].path.c_str(), mode & kAccess) != 0)
      n_alert(_("That didn't work with %s: %s"), nde::printable(items_[0].name).c_str(), std::strerror(errno));
    later();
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
        later();
    });
    return kKey;
  }

  std::vector<Item> items_;
  Shared &shared_;
  const nde::MimeTypes &types_;
  Page page_ = Page::General;
  int below_ = 0, highest_ = 0;
  std::optional<TreeDetails> tree_;
  std::optional<FileDetails> details_;
  std::optional<Media> media_;
  std::string sum_;
  bool summing_now_ = false;
  std::shared_ptr<std::atomic<bool>> stop_ = std::make_shared<std::atomic<bool>>(false);
  N_Task counting_, looking_, summing_;
  std::unique_ptr<nde::Command> probe_;
};

}  // namespace

void show_properties(const std::vector<Item> &items, Shared &shared) {
  if (items.empty()) return;
  N_Group::current(nullptr);
  (new Properties(items, shared))->show();
}

}  // namespace nexo
