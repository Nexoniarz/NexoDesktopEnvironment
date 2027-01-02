// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The page about the user and the other people of this computer.
#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_JPEG_Image.H>
#include <NTK/N_PNG_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

#include "account_dialogs.hpp"
#include "accounts.hpp"
#include "faces.hpp"
#include "former_pictures.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "passwords.hpp"
#include "picture.hpp"
#include "portrait.hpp"
#include "secret.hpp"
#include "text.hpp"
#include "window.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kKey = 36, kGap = 12, kWideKey = 220;
constexpr int kOwnPicture = 112, kPicture = 44, kRow = 60;
constexpr int kSavedSide = 384;  // the login screen shows it with 250 at most; AccountsService takes files up to 1 MiB

// Somebody with their picture and what kind of account it is. As a key, it opens what can be changed.
class PersonRow : public N_Button {
 public:
  PersonRow(int x, int y, int w, int h, int side, const nde::Portrait &portrait, std::string name, std::string kind)
      : N_Button(x, y, w, h), portrait_(portrait), side_(side), name_(std::move(name)), kind_(std::move(kind)) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
  }

 protected:
  void draw() override {
    N_Button::draw();
    const int inset = (h() - side_) / 2, left = x() + inset + side_ + 16, room = x() + w() - left - 8, middle = y() + h() / 2;
    portrait_.draw(x() + inset, y() + inset, side_);
    const bool large = side_ == kOwnPicture;
    n_font(NTK_HELVETICA_BOLD, N_Relief::type(large ? RELIEF_TYPE_2XL : RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT));
    n_draw(nde::shortened(name_, room).c_str(), left, middle - n_height() - 1, room, n_height(), NTK_ALIGN_LEFT, nullptr, 0);
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LABEL).size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    n_draw(nde::shortened(kind_, room).c_str(), left, middle + 1, room, n_height(), NTK_ALIGN_LEFT, nullptr, 0);
  }

 private:
  const nde::Portrait &portrait_;
  const int side_;
  const std::string name_, kind_;
};

// One of the pictures to choose from.
class FaceKey : public N_Button {
 public:
  // `can_go` shows a cross in its corner; on_cross() says whether that was pressed.
  FaceKey(int x, int y, int side, const nde::Portrait &portrait, bool can_go = false)
      : N_Button(x, y, side, side), portrait_(portrait), can_go_(can_go) {
    N_Relief::style(this, RELIEF_STYLE_QUIET);
  }

  bool on_cross() const { return can_go_ && Ntk::event_inside(x() + w() - kCross, y(), kCross, kCross); }

 protected:
  void draw() override {
    N_Button::draw();
    portrait_.draw(x() + kInset, y() + kInset, w() - 2 * kInset);
    if (!can_go_) return;
    N_Theme::fill_rounded(x() + w() - kCross, y(), kCross, kCross, nde::corner_of(kCross), N_Relief::color(RELIEF_PLANE));
    if (N_Image *cross = nde::first_icon({"window-close-symbolic", "edit-delete-symbolic"}, kCrossIcon))
      cross->draw(x() + w() - (kCross + cross->w()) / 2, y() + (kCross - cross->h()) / 2);
  }

 private:
  static constexpr int kInset = 6, kCross = 24, kCrossIcon = 14;
  const nde::Portrait &portrait_;
  const bool can_go_;
};

// They have the size in which they are saved.
std::unique_ptr<N_RGB_Image> own_face(std::span<const unsigned char> jpeg) {
  auto picture = std::make_unique<N_JPEG_Image>(nullptr, jpeg.data(), static_cast<int>(jpeg.size()));
  return picture->fail() ? nullptr : std::move(picture);
}

// "zofia, administrator"
std::string kind_text(const std::string &login, bool administrator) {
  // TRANSLATORS: %s is the name to log in with
  return nde::format(administrator ? _("%s, administrator") : _("%s, standard account"), nde::printable(login));
}

// The middle of a picture as a square, for people who don't want to cut it first.
std::unique_ptr<N_RGB_Image> square_of(const N_RGB_Image &image) {
  const int side = std::min(image.data_w(), image.data_h()), depth = image.d();
  const int line = image.ld() != 0 ? image.ld() : image.data_w() * depth;
  const auto *from = reinterpret_cast<const unsigned char *>(image.data()[0]) + static_cast<std::ptrdiff_t>((image.data_h() - side) / 2) * line +
                     static_cast<std::ptrdiff_t>((image.data_w() - side) / 2) * depth;
  const N_RGB_Image middle(from, side, side, depth, line);  // only looks at it
  std::unique_ptr<N_Image> out(middle.copy(side, side));
  // By halves, as each step looks only at the nearest points.
  while (out->w() > 2 * kSavedSide) out.reset(out->copy(out->w() / 2, out->h() / 2));
  if (out->w() > kSavedSide) out.reset(out->copy(kSavedSide, kSavedSide));
  return std::unique_ptr<N_RGB_Image>(dynamic_cast<N_RGB_Image *>(out.release()));
}

// Where login managers and other desktops look for it.
fs::path own_picture() { return nde::myself().home / ".face"; }

bool save_picture(const std::unique_ptr<N_RGB_Image> &whole) {
  const std::unique_ptr<N_RGB_Image> square = whole && whole->data_w() > 0 && whole->data_h() > 0 ? square_of(*whole) : nullptr;
  if (!square) return false;
  // Beside it first, so that a full disk doesn't cost the old one.
  const fs::path to = own_picture(), part = to.string() + ".part";
  std::error_code error;
  if (n_write_png(part.c_str(), square.get()) != 0) {
    fs::remove(part, error);
    return false;
  }
  // The old one is kept, so that it can be had again. Without room for that it stays in use.
  if (!keep_picture(to)) {
    fs::remove(part, error);
    return false;
  }
  fs::rename(part, to, error);
  return !error;
}

bool is_nixos() {
  std::error_code error;
  return fs::exists("/etc/NIXOS", error);
}

}  // namespace

void SettingsWindow::fill_accounts() {
  portraits_.clear();
  add_title(_("Accounts"));
  add_own_account();
  add_other_people();
  if (!page_trouble_.empty()) add_text(page_trouble_);
}

// What the system has said about a change. It is shown until the next one.
std::function<void(bool)> SettingsWindow::account_changed() {
  page_trouble_.clear();
  return [this](bool worked) {
    if (!worked) page_trouble_ = _("The system refused to do that.");
    refresh();
  };
}

N_Button *SettingsWindow::add_person(const std::string &shown, const std::string &picture, const std::string &kind, int side, int height) {
  portraits_.push_back(std::make_unique<nde::Portrait>(shown, picture));
  auto *row = new PersonRow(left(), y_, room(), height, side, *portraits_.back(), nde::printable(shown), kind);
  y_ += height + kGap / 2;
  return row;
}

void SettingsWindow::add_own_account() {
  const nde::Self self = nde::myself();
  const std::optional<Account> account = accounts_.with_id(getuid());
  const std::string shown = account ? account->shown : self.shown, picture = nde::picture_of(self.home, self.name);
  // Without the service nobody says which kind it is.
  N_Button *row = add_person(shown, picture, account ? kind_text(self.name, account->administrator) : nde::printable(self.name), kOwnPicture, kOwnPicture + kGap);
  const auto choose = [this] {
    choosing_face_ = !choosing_face_;
    refresh();
  };
  row->on(choose);
  y_ += kGap / 2;
  const auto key = [this](const std::string &text, int column, std::function<void()> press) {
    N_Button *it = add_key(text, left() + column * (kWideKey + kGap));
    it->size(kWideKey, kKey);
    it->on(std::move(press));
  };
  key(_("Choose a picture…"), 0, choose);
  if (!picture.empty()) key(_("Without a picture"), 1, [this] { remove_picture(); });
  y_ += kKey + kGap;
  if (choosing_face_) add_faces();
  if (account) key(_("Change the name…"), 0, [this, account] {
    if (const auto name = ask_shown_name(account->shown)) accounts_.set_shown(*account, *name, account_changed());
    refresh();
  });
  key(_("Change the password…"), account ? 1 : 0, [this] { change_own_password(); });
  y_ += kKey + 2 * kGap;
}

void SettingsWindow::add_faces() {
  constexpr int kSide = 84;
  const int columns = std::max((room() + kGap) / (kSide + kGap), 1);
  int column = 0;
  const auto add = [&](std::unique_ptr<nde::Portrait> portrait, bool can_go) {
    portraits_.push_back(std::move(portrait));
    auto *key = new FaceKey(left() + column * (kSide + kGap), y_, kSide, *portraits_.back(), can_go);
    if (++column == columns) {
      column = 0;
      y_ += kSide + kGap;
    }
    return key;
  };
  const auto end_line = [&] {
    if (column > 0) y_ += kSide + kGap;
    column = 0;
  };
  for (const std::span<const unsigned char> jpeg : kFaces)
    if (auto face = own_face(jpeg))
      add(std::make_unique<nde::Portrait>(std::move(face)), false)->on([this, jpeg] { use_picture(save_picture(own_face(jpeg))); });
  end_line();
  const std::vector<fs::path> former = former_pictures();
  if (!former.empty()) add_heading(_("Pictures you had before"));
  for (const fs::path &file : former) {
    FaceKey *key = add(std::make_unique<nde::Portrait>("", file.string()), true);
    key->on([this, key, file] {
      if (!key->on_cross()) return use_picture(save_picture(Picture::first(file.string())));
      if (n_choice("%s", _("Cancel"), _("Remove"), nullptr, _("Remove this picture from the list for good?")) != 1) return;
      std::error_code error;
      fs::remove(file, error);
      refresh();
    });
  }
  end_line();
  N_Button *file = add_key(_("From a file…"), left());
  file->size(kWideKey, kKey);
  file->on([this] { choose_picture(); });
  y_ += kKey + 2 * kGap;
}

void SettingsWindow::choose_picture() {
  nde::FileQuestion question = nde::background_question({});
  question.title = _("Your picture");
  ask_for_file(std::move(question), [this](const std::string &file) { use_picture(save_picture(Picture::first(file))); });
}

void SettingsWindow::use_picture(bool saved) {
  const auto done = account_changed();
  if (!saved) {
    page_trouble_ = _("This picture can't be used.");
    refresh();
    return;
  }
  choosing_face_ = false;
  // For login screens that can't look into a home folder. Ours can, so nobody has to hear if this doesn't work.
  if (const auto account = accounts_.with_id(getuid())) accounts_.set_picture(*account, own_picture().string(), [this](bool) { refresh(); });
  done(true);
}

void SettingsWindow::remove_picture() {
  if (n_choice("%s", _("Cancel"), _("Remove"), nullptr, _("Remove your picture?")) != 1) return;
  const auto done = account_changed();
  bool worked = keep_picture(own_picture());
  if (!worked) return done(false);
  for (const char *ending : {"", ".icon"}) {
    std::error_code error;
    fs::remove(own_picture().string() + ending, error);
    if (error) worked = false;
  }
  if (const auto account = accounts_.with_id(getuid())) accounts_.set_picture(*account, "", done);
  done(worked);
}

// passwd does it: it asks for the old one, knows the system's rules, and tells the keyring.
void SettingsWindow::change_own_password() {
  auto password = ask_new_password("");
  if (!password || asked_) return;
  page_trouble_.clear();
  constexpr double kPatience = 30;
  asked_ = std::make_unique<nde::Command>(std::vector<std::string>{"passwd"}, nullptr, [this](const nde::Command::Result &result) {
    const std::unique_ptr<nde::Command> old = std::move(asked_);
    if (result.worked) {
      page_trouble_ = _("The password has been changed.");
    } else {
      const std::string why = nde::printable(complaint_of(result.output + "\n" + result.errors));
      page_trouble_ = _("The password is still the old one.") + (why.empty() ? "" : "\n" + why);
    }
    refresh();
  }, kPatience);
  // It takes them in this order, and stops at the first that is wrong.
  for (const std::string *line : {&password->old, &password->wanted, &password->wanted}) asked_->answer(*line);
  nde::wipe(password->old);
  nde::wipe(password->wanted);
}

void SettingsWindow::add_other_people() {
  add_heading(_("Other people"));
  if (!accounts_.available()) return add_text(_("To add and change people, this needs AccountsService (accounts-daemon), which isn't there."));
  for (const Account &one : accounts_.all()) {
    if (one.id == static_cast<std::int64_t>(getuid())) continue;
    N_Button *row = add_person(one.shown, one.picture, kind_text(one.name, one.administrator), kPicture, kRow);
    row->on([this, path = one.path] {
      person_ = person_ == path ? "" : path;
      refresh();
    });
    if (person_ == one.path) add_person_keys(one);
  }
  N_Button *add = add_key(_("Add somebody…"), left());
  add->size(kWideKey, kKey);
  add->on([this] { add_account(); });
  y_ += kKey + kGap;
  // Its settings have the last word there.
  if (is_nixos()) add_text(_("This is NixOS: accounts that are in its configuration become again what they are there when the system is rebuilt. Those that you add here stay, unless users.mutableUsers is off."));
}

void SettingsWindow::add_person_keys(const Account &account) {
  add_switch(_("Administrator"), account.administrator, [this, account](bool on) { accounts_.set_administrator(account, on, account_changed()); });
  N_Button *password = add_key(_("New password…"), left());
  password->size(kWideKey, kKey);
  password->on([this, account] {
    auto wanted = ask_new_password(nde::printable(account.shown));
    if (!wanted) return;
    accounts_.set_password(account.path, hash_of(wanted->wanted), account_changed());
    nde::wipe(wanted->wanted);
  });
  N_Button *remove = add_key(_("Remove…"), left() + kWideKey + kGap);
  remove->size(kWideKey, kKey);
  remove->on([this, account] { remove_account(account); });
  y_ += kKey + 2 * kGap;
}

void SettingsWindow::add_account() {
  auto wanted = ask_new_account();
  if (!wanted) return;
  const auto done = account_changed();
  // Now, so that the password doesn't have to wait for an answer.
  const std::string hash = hash_of(wanted->password);
  nde::wipe(wanted->password);
  if (hash.empty()) return done(false);
  accounts_.add(wanted->name, wanted->shown, wanted->administrator, [this, hash, done](const std::string &path) {
    if (path.empty()) return done(false);
    person_ = path;
    accounts_.set_password(path, hash, [this](bool worked) {
      if (!worked) page_trouble_ = _("The account has no password yet, so nobody can log in with it. Give it a new one.");
      refresh();
    });
  });
}

void SettingsWindow::remove_account(const Account &account) {
  const std::string question = nde::format(_("Remove %s? Files that are deleted can't be brought back."), nde::printable(account.shown));
  constexpr int kKeep = 1, kDelete = 2;
  const int chosen = n_choice("%s", _("Cancel"), _("Keep the files"), _("Delete the files"), question.c_str());
  if (chosen != kKeep && chosen != kDelete) return;
  accounts_.remove(account, chosen == kDelete, account_changed());
}

}  // namespace nexo
