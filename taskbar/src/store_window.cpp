// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "store_window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Progress.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <utility>

#include "facts.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "text.hpp"

namespace nde {

namespace {

constexpr int kWidth = 480, kEdge = 20, kGap = 10, kInner = kWidth - 2 * kEdge;
constexpr int kIcon = 64, kKey = 36, kTitle = 30, kAbout = 44, kFacts = 226, kStatus = 24, kBar = 8;
constexpr int kHeight = 2 * kEdge + kIcon + kGap + kFacts + kStatus + kBar + 2 * kGap + kKey;

// The last line that says something; they end with a carriage return where a terminal would overwrite them.
std::string last_line(const std::string &text) {
  constexpr const char *kEnds = "\r\n";
  const std::size_t end = text.find_last_not_of(kEnds);
  if (end == std::string::npos) return {};
  const std::size_t from = text.find_last_of(kEnds, end);
  return printable(text.substr(from == std::string::npos ? 0 : from + 1, end - (from == std::string::npos ? 0 : from + 1) + 1));
}

}  // namespace

StoreWindow::StoreWindow(StoreProgram program, const std::string &icon, bool installed, Host host)
    : N_Double_Window(kWidth, kHeight), program_(std::move(program)), host_(std::move(host)), installed_(installed) {
  xclass("nexo-taskbar");
  copy_label(printable(program_.name).c_str());
  color(N_Relief::color(RELIEF_PLANE));
  auto *picture = new N_Box(kEdge, kEdge, kIcon, kIcon);
  N_Image *image = icon.empty() ? nullptr : find_icon(icon, kIcon);
  picture->image(image ? image : generic_icon(kIcon));
  constexpr int kLeft = kEdge + kIcon + kEdge, kRoom = kWidth - kEdge - kLeft;
  auto *name = new N_Box(kLeft, kEdge - 4, kRoom, kTitle);
  name->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  name->labelfont(NTK_HELVETICA_BOLD);
  name->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
  n_font(name->labelfont(), name->labelsize());
  name->copy_label(shortened(printable(program_.name), kRoom).c_str());
  auto *about = new N_Box(kLeft, kEdge + kTitle - 4, kRoom, kAbout);
  about->align(NTK_ALIGN_LEFT | NTK_ALIGN_TOP | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP | NTK_ALIGN_CLIP);
  about->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  about->copy_label(printable(program_.about).c_str());
  int y = kEdge + kIcon + kGap;
  facts_ = new N_Group(kEdge, y, kInner, kFacts);
  facts_->color(color());  // the card has round corners
  facts_->resizable(nullptr);
  facts_->end();
  y += kFacts;
  status_ = new N_Box(kEdge, y, kInner, kStatus);
  status_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  status_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  y += kStatus;
  progress_ = new N_Progress(kEdge, y, kInner, kBar);
  progress_->hide();
  y = kHeight - kEdge - kKey;
  constexpr int kWide = 130;
  const auto key = [y](int place, int width) { return new N_Button(kWidth - kEdge - width - place * (width + kGap), y, width, kKey); };
  close_ = key(0, kWide);
  close_->on([this] {
    if (working_) stop();
    else hide();
  });
  get_ = key(1, kWide);
  get_->on([this] {
    if (!installed_) return work(flatpak_install(program_), _("Installing…"));
    if (n_choice(_("Remove %s from this computer?"), _("Keep it"), _("Remove"), nullptr, printable(program_.name).c_str()) == 1)
      work(flatpak_remove(program_.id), _("Removing…"));
  });
  start_ = key(2, kWide);
  start_->copy_label(_("Open"));
  start_->on([this] {
    hide();
    host_.start();
  });
  callback([](N_Widget *w, void *) {
    auto *self = static_cast<StoreWindow *>(w);
    if (!self->working_) self->hide();  // what is going on can only be stopped on purpose
  });
  end();
  fill({});
  look();
}

void StoreWindow::open() {
  position(Ntk::x() + (Ntk::w() - w()) / 2, Ntk::y() + (Ntk::h() - h()) / 3);
  show();
  ask_details();
}

void StoreWindow::look() {
  if (installed_) start_->show();
  else start_->hide();
  get_->copy_label(installed_ ? _("Remove…") : _("Install"));
  N_Relief::style(get_, installed_ ? RELIEF_STYLE_KEY : RELIEF_STYLE_PRIMARY);
  close_->copy_label(working_ ? _("Stop") : _("Close"));
  for (N_Button *key : {get_, start_}) {
    if (working_) key->deactivate();
    else key->activate();
  }
  progress_->indeterminate(working_);
  if (working_) progress_->show();
  else progress_->hide();
  redraw();
}

void StoreWindow::ask_details() {
  constexpr double kPatience = 30;
  status_->copy_label(_("Asking about it…"));
  command_ = std::make_unique<Command>(
      flatpak_details(program_, installed_), nullptr,
      [this](const Command::Result &result) {
        const auto old = std::move(command_);
        status_->copy_label(result.worked ? "" : _("Flatpak tells nothing more about it. There may be no connection."));
        fill(read_store_details(result.output));
      },
      kPatience);
}

void StoreWindow::fill(const std::map<std::string, std::string> &details) {
  const auto value = [&details](const char *key) {
    const auto it = details.find(key);
    return it == details.end() ? std::string() : printable(it->second);
  };
  Facts facts;
  const auto add = [&facts](const char *name, const std::string &text) {
    if (!text.empty()) facts.emplace_back(name, text);
  };
  const std::string version = value("Version");
  add(_("Version"), version.empty() ? printable(program_.version) : version);
  add(_("To download"), value("Download Size"));
  add(_("Size on the disk"), value("Installed Size"));
  add(_("License"), value("License"));
  add(_("From"), program_.remote.empty() ? value("Origin") : program_.remote);
  add(_("Last changed"), value("Date").substr(0, std::string_view("2027-01-02").size()));
  facts_->clear();
  N_Group *before = N_Group::current();
  facts_->begin();
  add_facts(facts_->x(), facts_->y(), facts_->w(), facts);
  facts_->end();
  N_Group::current(before);
  redraw();
}

void StoreWindow::work(const std::vector<std::string> &command, const std::string &what) {
  working_ = true;
  status_->copy_label(what.c_str());
  look();
  command_ = std::make_unique<Command>(
      command,
      [this](std::string &heard) {
        if (const std::string line = last_line(heard); !line.empty()) {
          n_font(status_->labelfont(), status_->labelsize());
          status_->copy_label(shortened(line, status_->w()).c_str());
          redraw();
        }
      },
      [this](const Command::Result &result) { worked(result); });
}

void StoreWindow::worked(const Command::Result &result) {
  const auto old = std::move(command_);
  working_ = false;
  if (result.worked) {
    installed_ = !installed_;
    status_->copy_label(installed_ ? _("It is installed.") : _("It is removed."));
    host_.changed();
  } else {
    const std::string why = last_line(result.errors);
    status_->copy_label(shortened(why.empty() ? _("That didn't work.") : why, status_->w()).c_str());
    status_->copy_tooltip(printable(result.errors).c_str());
  }
  look();
}

void StoreWindow::stop() {
  command_.reset();  // Flatpak puts programs in their place at the very end, so nothing is left half done
  working_ = false;
  status_->copy_label(_("Stopped."));
  look();
}

}  // namespace nde
