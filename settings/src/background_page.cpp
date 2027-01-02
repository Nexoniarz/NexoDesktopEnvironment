// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The background: a gallery, pictures that change by themselves, and patterns.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Segmented.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <system_error>
#include <utility>

#include "colours.hpp"
#include "file_work.hpp"
#include "i18n.hpp"
#include "look.hpp"
#include "menus.hpp"
#include "style_picker.hpp"
#include "text.hpp"
#include "wallpaper_list.hpp"
#include "window.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kKey = 36, kGap = 12;
constexpr int kPreviewWidth = 360;
constexpr int kPictureWidth = 144, kPictureHeight = 90;
constexpr std::size_t kAtOnce = 24;  // pictures, before one asks for more
constexpr std::uint64_t kBiggestFile = 64ULL << 20;

// The screen, small.
class Preview : public N_Box {
 public:
  Preview(int x, int y, int w, int h, const nde::Wallpaper &wallpaper)
      : N_Box(x, y, w, h), wallpaper_(wallpaper) {}

 protected:
  void draw() override {
    wallpaper_.draw(x(), y(), w(), h());
    nde::round_off(x(), y(), w(), h(), N_Relief::radius(RELIEF_RADIUS_PLANE), parent()->color());
  }

 private:
  const nde::Wallpaper &wallpaper_;
};

// One that "Add to the gallery…" has copied.
bool is_own_picture(const std::string &file) {
  return !file.empty() && fs::path(file).parent_path() == nde::own_backgrounds();
}

nde::PictureFile as_file(const fs::path &path) {
  std::error_code error;
  std::string end = path.extension().string();
  std::ranges::transform(end, end.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  const std::uintmax_t size = fs::file_size(path, error);
  if (error) return {path, {}, 0, 0};
  const auto time = fs::last_write_time(path, error).time_since_epoch();
  return {path, end == ".png" ? "image/png" : "image/jpeg", size, std::chrono::duration_cast<std::chrono::seconds>(time).count()};
}

std::string folder_label(const nde::PictureFolder &folder) {
  using Kind = nde::PictureFolder::Kind;
  switch (folder.kind) {
    case Kind::Own: return _("My gallery");
    case Kind::Pictures: return _("My pictures");
    // TRANSLATORS: the pictures that came with the system; %s is their folder
    case Kind::System: return nde::format(_("Of the system: %s"), nde::printable(folder.folder.string()));
    case Kind::Other: break;
  }
  return nde::printable(folder.folder.string());
}

}  // namespace

void SettingsWindow::add_preview() {
  int x = 0, y = 0, width = 0, height = 0;
  Ntk::screen_xywh(x, y, width, height, screen_num());
  if (width <= 0 || height <= 0) return;
  const double scale = static_cast<double>(kPreviewWidth) / width;
  const int high = std::max(static_cast<int>(height * scale), 1);
  if (preview_style_ != style_ || preview_width_ != width || preview_.outdated()) {  // reading a picture takes its time
    preview_style_ = style_;
    preview_width_ = width;
    preview_.prepare(style_, kPreviewWidth, high, scale);
  }
  new Preview(left(), y_, kPreviewWidth, high, preview_);
  y_ += high + kGap;
}

void SettingsWindow::fill_background() {
  add_title(_("Background"));
  if (!has_settings()) return;
  const auto own = nde::read_monitor_files(settings_.text(nde::kWallpaperOf));
  const auto mine = own.find(background_monitor_);
  style_.picture = mine == own.end() ? settings_.text(nde::kWallpaper) : mine->second;
  style_.fit = settings_.text(nde::kWallpaperFit);
  style_.pattern = nde::pattern_by_name(settings_.text(nde::kWallpaperPattern)).value_or(style_.pattern);
  style_.hue = nde::hue_by_name(settings_.text(nde::kWallpaperColour)).value_or(style_.hue);
  const int top = y_;
  add_preview();

  const int below = y_;
  constexpr int kChooseWidth = 180;
  const bool beside = room() >= kPreviewWidth + kGap + kChooseWidth;
  const int x = beside ? left() + kPreviewWidth + kGap : left();
  if (beside) y_ = top;
  const auto key = [&](const std::string &text, std::function<void()> pressed) {
    auto *button = new N_Button(x, y_, kChooseWidth, kKey);
    button->copy_label(text.c_str());
    button->on(std::move(pressed));
    y_ += kKey + kGap;
  };
  key(_("Choose a picture…"), [this] {
    ask_for_file(nde::background_question(style_.picture), [this](const std::string &file) { use_picture(file, {}); });
  });
  if (!settings_.text(nde::kWallpaper).empty())
    key(_("Without a picture"), [this] { settings_.set(nde::kWallpaper, std::string()); });
  // TRANSLATORS: copies a picture to the backgrounds of the user
  key(_("Add to the gallery…"), [this] { ask_for_file(nde::background_question({}), [this](const std::string &file) { add_to_gallery(file); }); });
  if (is_own_picture(style_.picture)) key(_("Remove from the gallery"), [this] { remove_from_gallery(style_.picture); });
  y_ = std::max(y_, below);
  if (!style_.picture.empty()) add_fit();
  add_monitor_choice();

  auto *parts = new N_Segmented(left(), y_, std::min(room(), 360), kKey);
  for (const char *name : {_("Pictures"), _("Patterns")}) parts->add(name);
  parts->value(patterns_shown_ ? 1 : 0);
  parts->on([this, parts] {
    patterns_shown_ = parts->value() == 1;
    refresh();
  });
  y_ += kKey + 2 * kGap;
  if (patterns_shown_) {
    add_patterns();
  } else {
    add_gallery();
    add_slideshow();
  }
  add_heading(_("Icons on the desktop"));
  add_setting_switch(_("Files of the desktop folder"), nde::kDesktopIcons);
  add_setting_switch(_("Disks of this computer"), nde::kDesktopDrives);
  add_setting_switch(_("Sticks and memory cards"), nde::kDesktopRemovable);
  add_setting_switch(_("Home folder"), nde::kDesktopHome);
  add_setting_switch(_("Trash"), nde::kDesktopTrash);
}

void SettingsWindow::add_patterns() {
  nde::add_style_choices(left(), y_, style_.pattern, style_.hue, [this] {
    settings_.set(nde::kWallpaperPattern, std::string(nde::name_of(style_.pattern)));
    settings_.set(nde::kWallpaperColour, std::string(nde::info(style_.hue).name));
    settings_.set(nde::kWallpaper, std::string());
  });
  y_ += nde::kStyleHeight + kGap;
}

void SettingsWindow::add_fit() {
  static constexpr std::array<const char *, 5> kFits{"fill", "fit", "center", "stretch", "tile"};
  auto *fit = new N_Segmented(left(), y_, room(), kKey);
  // TRANSLATORS: how a picture fits the screen; short, as the five are side by side
  for (const char *name : {_("Fill"), _("Show all"), _("Middle"), _("Stretch"), _("Tiles")}) fit->add(name);
  fit->value(static_cast<int>(std::ranges::find(kFits, style_.fit) - kFits.begin()));
  fit->on([this, fit] {
    const auto chosen = static_cast<std::size_t>(fit->value());
    if (chosen < kFits.size()) settings_.set(nde::kWallpaperFit, std::string(kFits[chosen]));
  });
  y_ += kKey + kGap;
}

// With more than one: each may have a picture of its own.
void SettingsWindow::add_monitor_choice() {
  std::vector<std::string> monitors;
  if (displays_.ok())
    for (const nde::Display &display : displays_.read())
      if (display.on) monitors.push_back(display.name);
  if (std::ranges::find(monitors, background_monitor_) == monitors.end()) background_monitor_.clear();
  if (monitors.size() < 2) return;
  std::vector<std::string> names{_("All that have none of their own")};
  names.insert(names.end(), monitors.begin(), monitors.end());
  const auto at = std::ranges::find(monitors, background_monitor_);
  add_menu(_("Monitor"), names, at == monitors.end() ? 0 : static_cast<int>(at - monitors.begin()) + 1, [this, monitors](int i) {
    background_monitor_ = i > 0 && static_cast<std::size_t>(i) <= monitors.size() ? monitors[static_cast<std::size_t>(i) - 1] : "";
    refresh();
  });
  auto own = nde::read_monitor_files(settings_.text(nde::kWallpaperOf));
  if (background_monitor_.empty() || !own.contains(background_monitor_)) return;
  N_Button *same = add_key(_("Same as the others"), left());
  same->on([this, own]() mutable {
    own.erase(background_monitor_);
    settings_.set(nde::kWallpaperOf, nde::monitor_files_text(own));
  });
  y_ += kKey + kGap;
}

void SettingsWindow::use_picture(const std::string &file, const std::string &folder) {
  if (!background_monitor_.empty()) {
    auto own = nde::read_monitor_files(settings_.text(nde::kWallpaperOf));
    own[background_monitor_] = file;
    settings_.set(nde::kWallpaperOf, nde::monitor_files_text(own));
    return;
  }
  settings_.set(nde::kWallpaperFolder, folder);
  settings_.set(nde::kWallpaper, file);
}

void SettingsWindow::add_to_gallery(const std::string &file) {
  if (file.empty() || !shown()) return;
  const fs::path folder = nde::own_backgrounds();
  std::error_code error;
  fs::create_directories(folder, error);
  const fs::path target = folder / nde::free_name(folder, fs::path(file).filename().string());
  if (!error) fs::copy_file(file, target, error);
  gallery_trouble_ = error ? nde::format(_("The picture can't be copied: %s"), error.message()) : std::string();
  if (!error) {
    gallery_folder_ = folder;
    use_picture(target.string(), folder.string());
  }
  gallery_read_ = false;
  patterns_shown_ = false;
  refresh();
}

void SettingsWindow::show_picture_menu(const std::string &file) {
  nde::Menu menu;
  menu.add(_("Use as background"), "preferences-desktop-wallpaper-symbolic", [this, file] { use_picture(file, gallery_folder_.string()); });
  if (is_own_picture(file)) menu.add(_("Remove from the gallery"), "user-trash-symbolic", [this, file] { remove_from_gallery(file); });
  menu.show_at(Ntk::event_x(), Ntk::event_y(), 0, 0);
}

// Into the trash, from where it can come back. Those of the system and the user's own
// folders aren't ours to clean.
void SettingsWindow::remove_from_gallery(const std::string &file) {
  if (!is_own_picture(file)) return;
  const int error = nde::move_to_trash(file, nde::data_folders().front());
  gallery_trouble_ = error != 0 ? nde::format(_("The picture can't be removed: %s"), std::strerror(error)) : std::string();
  if (error == 0) {
    if (settings_.text(nde::kWallpaper) == file) settings_.set(nde::kWallpaper, std::string());
    auto own = nde::read_monitor_files(settings_.text(nde::kWallpaperOf));
    if (std::erase_if(own, [&file](const auto &one) { return one.second == file; }) > 0)
      settings_.set(nde::kWallpaperOf, nde::monitor_files_text(own));
  }
  gallery_read_ = false;
  refresh();
}

void SettingsWindow::read_gallery() {
  if (gallery_read_) return;
  gallery_read_ = true;
  gallery_folders_ = nde::picture_folders();
  const std::string wanted = settings_.text(nde::kWallpaperFolder);
  if (gallery_folder_.empty()) gallery_folder_ = wanted;
  if (gallery_folder_.empty() && !gallery_folders_.empty()) gallery_folder_ = gallery_folders_.front().folder;
  if (!gallery_folder_.empty() && std::ranges::find(gallery_folders_, gallery_folder_, &nde::PictureFolder::folder) == gallery_folders_.end())
    gallery_folders_.push_back({nde::PictureFolder::Kind::Other, gallery_folder_});
  gallery_.clear();
  if (!gallery_folder_.empty())
    for (const fs::path &file : nde::pictures_in(gallery_folder_)) gallery_.push_back(as_file(file));
  gallery_shown_ = kAtOnce;
}

void SettingsWindow::show_gallery(const fs::path &folder) {
  gallery_folder_ = folder;
  gallery_read_ = false;
  gallery_trouble_.clear();
  refresh();
}

void SettingsWindow::add_gallery() {
  read_gallery();
  std::vector<std::string> names;
  for (const nde::PictureFolder &folder : gallery_folders_) names.push_back(folder_label(folder));
  names.emplace_back(_("Another folder…"));
  const auto at = std::ranges::find(gallery_folders_, gallery_folder_, &nde::PictureFolder::folder);
  add_menu(_("Pictures from"), names, at == gallery_folders_.end() ? -1 : static_cast<int>(at - gallery_folders_.begin()), [this](int i) {
    if (i < 0) return;
    if (static_cast<std::size_t>(i) < gallery_folders_.size()) return show_gallery(gallery_folders_[static_cast<std::size_t>(i)].folder);
    refresh();  // or the menu would say so while nothing is chosen
    nde::FileQuestion question;
    question.kind = nde::FileQuestion::Kind::Folder;
    question.title = _("Folder with pictures");
    question.where = gallery_folder_;
    ask_for_file(std::move(question), [this](const std::string &folder) { show_gallery(folder); });
  });
  if (!gallery_trouble_.empty()) add_text(gallery_trouble_);
  if (gallery_.empty()) add_text(_("There are no pictures here. “Add to the gallery…” brings some in, or choose another folder."));
  thumbnails_.room(kPictureWidth, kPictureHeight);
  const int columns = std::max((room() + kGap) / (kPictureWidth + kGap), 1);
  const int width = (room() + kGap) / columns - kGap;
  const std::size_t count = std::min(gallery_.size(), gallery_shown_);
  for (std::size_t i = 0; i < count; ++i) {
    const int column = static_cast<int>(i) % columns;
    const std::string file = gallery_[i].path.string();
    nde::add_choice(left() + column * (width + kGap), y_, width, kPictureHeight,
                    nde::printable(gallery_[i].path.filename().string()), [this, file] { return style_.picture == file; },
                    [this, i](int x, int y, int w, int h) { draw_thumbnail(i, x, y, w, h); })
        ->on([this, file] {
          if (Ntk::event_button() == NTK_RIGHT_MOUSE) return show_picture_menu(file);
          use_picture(file, gallery_folder_.string());
        });
    if (column == columns - 1 || i + 1 == count) y_ += kPictureHeight + kGap;
  }
  if (count == gallery_.size()) return;
  add_key(_("Show more"), left())->on([this] {
    gallery_shown_ += kAtOnce;
    refresh();
  });
  y_ += kKey + kGap;
}

void SettingsWindow::draw_thumbnail(std::size_t index, int x, int y, int w, int h) {
  n_rectf(x, y, w, h, N_Relief::color(RELIEF_WELL));
  if (index >= gallery_.size()) return;
  if (N_RGB_Image *picture = thumbnails_.of(gallery_[index], kBiggestFile))
    picture->draw(x + (w - picture->w()) / 2, y + (h - picture->h()) / 2);
}

void SettingsWindow::add_slideshow() {
  if (settings_.text(nde::kWallpaper).empty()) return;
  static constexpr std::array<int, 8> kMinutes{0, 1, 5, 15, 30, 60, 180, 1440};
  const std::vector<std::string> names{_("Never"), _("Every minute"), _("Every 5 minutes"), _("Every 15 minutes"),
                                       _("Every half hour"), _("Every hour"), _("Every 3 hours"), _("Every day")};
  const auto at = std::ranges::find(kMinutes, settings_.number(nde::kWallpaperEvery));
  add_menu(_("Another picture of this folder"), names, at == kMinutes.end() ? -1 : static_cast<int>(at - kMinutes.begin()), [this](int i) {
    if (i >= 0 && static_cast<std::size_t>(i) < kMinutes.size())
      settings_.set(nde::kWallpaperEvery, std::int64_t{kMinutes[static_cast<std::size_t>(i)]});
  });
  if (settings_.number(nde::kWallpaperEvery) > 0) add_setting_switch(_("In no order"), nde::kWallpaperShuffled);
}

}  // namespace nexo
