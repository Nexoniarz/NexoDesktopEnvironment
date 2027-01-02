// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "window.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_Relief.H>
#include <NTK/Ntk.H>
#include <NTK/n_ask.H>
#include <NTK/n_draw.H>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <system_error>
#include <utility>

#include "ask_for_files.hpp"
#include "file_work.hpp"
#include "gallery.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "launch.hpp"
#include "menus.hpp"
#include "open_with.hpp"
#include "pictures.hpp"
#include "places.hpp"
#include "run_app.hpp"
#include "text.hpp"

namespace nexo {

namespace fs = std::filesystem;

namespace {

constexpr int kWidth = 960, kHeight = 680, kLeastWidth = 560, kLeastHeight = 320;
constexpr int kBar = 52, kKey = 40, kIcon = 20, kGap = 4, kEdge = 8, kSizeWidth = 72;
constexpr const char *kEditor = "nexo-screenshot", *kOwnEntry = "org.nexodesktop.Viewer.desktop";
constexpr uchar kDarkGround = 0x18, kLightCheck = 0xC8, kDarkCheck = 0x98;  // greys
constexpr int kCheck = 12;          // pixels of a square
constexpr double kStep = 1.25;      // of one step of the wheel or the keys

}  // namespace

// Where the picture is.
class ViewerWindow::Canvas : public N_Widget {
 public:
  explicit Canvas(ViewerWindow &owner) : N_Widget(0, 0, 10, 10), owner_(owner) {}

  void draw() override {
    n_push_clip(x(), y(), w(), h());
    draw_ground();
    if (owner_.picture_) {
      const View &v = owner_.view_;
      owner_.picture_->draw(x() + static_cast<int>(std::lround(v.left())), y() + static_cast<int>(std::lround(v.top())),
                            static_cast<int>(std::lround(v.width())), static_cast<int>(std::lround(v.height())));
    } else if (!owner_.reading_) {
      n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
      n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
      n_draw(_("This picture can't be shown."), x(), y(), w(), h(), NTK_ALIGN_CENTER | NTK_ALIGN_WRAP, nullptr, 0);
    }
    n_pop_clip();
  }

  // What can be told from the picture is the user's choice: one with the colour of the theme can't be.
  void draw_ground() const {
    const std::string chosen = owner_.settings_.text(nde::kViewerGround);
    if (chosen == "light") return n_rectf(x(), y(), w(), h(), NTK_WHITE);
    if (chosen == "dark") return n_rectf(x(), y(), w(), h(), n_rgb_color(kDarkGround));
    if (chosen != "checks") return n_rectf(x(), y(), w(), h(), owner_.fullscreen_active() ? NTK_BLACK : N_Relief::color(RELIEF_GROUND));
    n_rectf(x(), y(), w(), h(), n_rgb_color(kLightCheck));
    n_color(n_rgb_color(kDarkCheck));
    for (int row = 0; row * kCheck < h(); ++row)
      for (int column = row % 2; column * kCheck < w(); column += 2) n_rectf(x() + column * kCheck, y() + row * kCheck, kCheck, kCheck);
  }

  int handle(int event) override {
    View &view = owner_.view_;
    switch (event) {
      case NTK_ENTER: case NTK_LEAVE: return 1;
      case NTK_PUSH:
        if (Ntk::event_button() == NTK_RIGHT_MOUSE) {
          owner_.open_menu(Ntk::event_x(), Ntk::event_y());
          return 1;
        }
        if (Ntk::event_button() != NTK_LEFT_MOUSE) return 0;
        if (Ntk::event_clicks() > 0) {
          Ntk::event_clicks(0);
          owner_.toggle_full();
          return 1;
        }
        from_x_ = Ntk::event_x();
        from_y_ = Ntk::event_y();
        if (view.larger_than_room()) window()->cursor(NTK_CURSOR_MOVE);
        return 1;
      case NTK_DRAG:
        view.drag(Ntk::event_x() - from_x_, Ntk::event_y() - from_y_);
        from_x_ = Ntk::event_x();
        from_y_ = Ntk::event_y();
        redraw();
        return 1;
      case NTK_RELEASE:
        window()->cursor(NTK_CURSOR_DEFAULT);
        return 1;
      case NTK_MOUSEWHEEL:
        if (!owner_.picture_ || Ntk::event_dy() == 0) return 0;
        view.zoom(Ntk::event_dy() < 0 ? kStep : 1 / kStep, Ntk::event_x() - x(), Ntk::event_y() - y());
        owner_.tell();
        redraw();
        return 1;
      case NTK_DND_ENTER: case NTK_DND_DRAG: case NTK_DND_LEAVE: case NTK_DND_RELEASE: return 1;
      case NTK_PASTE: {
        const auto files = nde::files_from_addresses(std::string(Ntk::event_text(), static_cast<std::size_t>(Ntk::event_length())));
        if (files.size() == 1) owner_.open(files[0]);
        else if (!files.empty()) owner_.only(files);
        return 1;
      }
      default: return N_Widget::handle(event);
    }
  }

 private:
  ViewerWindow &owner_;
  int from_x_ = 0, from_y_ = 0;
};

ViewerWindow::ViewerWindow(const nde::MimeTypes &types) : N_Double_Window(kWidth, kHeight), types_(types), settings_([this] { redraw(); }) {
  xclass("nexo-viewer");
  color(N_Relief::color(RELIEF_PLANE));
  canvas_ = new Canvas(*this);
  gallery_ = new Gallery(types_, {.open = [this](const fs::path &file) { chosen_.clear(); from_gallery_ = true; show_file(file); },
                                  .open_only = [this](std::vector<fs::path> files) { from_gallery_ = true; only(std::move(files)); },
                                  .add_open_with = [this](nde::Menu &menu, const fs::path &file) { add_open_with(menu, file); },
                                  .edit = nde::has_program(kEditor) ? [this](const fs::path &file) { edit(file); } : std::function<void(const fs::path &)>(),
                                  .show_in_files = [this](const fs::path &file) { show_in_files(file); },
                                  .as_background = settings_.available() ? [this](const fs::path &file) { as_background(file); }
                                                                         : std::function<void(const fs::path &)>(),
                                  .went = [this] { tell(); }});
  gallery_->hide();
  left_ = {add_key("view-grid-symbolic", _("All pictures in this folder"), [this] { show_gallery(); }),
           add_key("go-previous-symbolic", _("Previous picture"), [this] { step(-1); }),
           add_key("go-next-symbolic", _("Next picture"), [this] { step(1); })};
  text_ = new N_Box(0, 0, 10, 10);
  text_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP);
  text_->labelcolor(N_Relief::color(RELIEF_TEXT));
  N_Button *smaller = add_key("zoom-out-symbolic", _("Smaller"), [this] { zoom(1 / kStep); });
  size_ = add_key("", _("Original size, or all of it"), [this] {
    if (view_.fits() && view_.zoom() < 1) view_.zoom_to(1);
    else view_.fit();
    tell();
    canvas_->redraw();
  });
  right_ = {smaller, size_, add_key("zoom-in-symbolic", _("Larger"), [this] { zoom(kStep); }),
            add_key("object-rotate-left-symbolic", _("Turn to the left"), [this] { turn(-1); }),
            add_key("object-rotate-right-symbolic", _("Turn to the right"), [this] { turn(1); }),
            add_key("document-edit-symbolic", _("Edit the picture…"), [this] { edit(file_); }),
            add_key("user-trash-symbolic", _("Move to the trash"), [this] { to_trash(); }),
            add_key("view-fullscreen-symbolic", _("Full screen"), [this] { toggle_full(); }),
            add_key("open-menu-symbolic", _("Menu"), nullptr)};
  right_.back()->on([this] {
    const N_Button &key = *right_.back();
    open_menu(key.x(), key.y());
  });
  end();
  resizable(canvas_);
  size_range(kLeastWidth, kLeastHeight);
  place();
  tell();
}

ViewerWindow::~ViewerWindow() {
  Ntk::remove_timeout(on_next, this);
  task_.cancel();
}

// An animation goes on for as long as it is shown.
void ViewerWindow::move_on() {
  Ntk::remove_timeout(on_next, this);
  if (!picture_ || !picture_->moves()) return;
  Ntk::add_timeout(picture_->next(), on_next, this);
  canvas_->redraw();
}

void ViewerWindow::on_next(void *self) { static_cast<ViewerWindow *>(self)->move_on(); }

N_Button *ViewerWindow::add_key(const char *icon, const std::string &name, std::function<void()> run) {
  auto *key = new N_Button(0, 0, kKey, kKey);
  N_Relief::style(key, RELIEF_STYLE_QUIET);
  key->labelcolor(N_Relief::color(RELIEF_TEXT));
  key->visible_focus(0);  // the arrow keys are for the pictures
  if (*icon) key->image(nde::find_icon(icon, kIcon));
  key->copy_tooltip(name.c_str());
  if (run) key->on(std::move(run));
  return key;
}

void ViewerWindow::place() {
  const bool full = fullscreen_active() != 0;
  const int below = h() - (full ? 0 : kBar), top = below + (kBar - kKey) / 2;
  canvas_->resize(0, 0, w(), below);
  gallery_->resize(0, 0, w(), h());
  view_.room(w(), below);
  int left = kEdge, right = w() - kEdge;
  for (N_Button *key : left_) {
    key->resize(left, top, kKey, kKey);
    left += kKey + kGap;
  }
  for (auto it = right_.rbegin(); it != right_.rend(); ++it) {
    const int width = *it == size_ ? kSizeWidth : kKey;
    right -= width;
    (*it)->resize(right, top, width, kKey);
    right -= kGap;
  }
  text_->resize(left + kEdge, top, std::max(right - left - 2 * kEdge, 1), kKey);
}

void ViewerWindow::resize(int x, int y, int w, int h) {
  N_Double_Window::resize(x, y, w, h);
  if (!text_ || right_.empty()) return;  // still being made
  place();
  tell();
  redraw();
}

std::vector<fs::path> ViewerWindow::all() const {
  return chosen_.empty() ? pictures_beside(file_.parent_path()) : chosen_;
}

bool ViewerWindow::in_gallery() const { return gallery_->visible() != 0; }

void ViewerWindow::open(const fs::path &wanted) {
  chosen_.clear();
  std::error_code error;
  const bool folder = fs::is_directory(wanted, error);
  if (!wanted.empty() && !folder) return show_file(wanted);
  file_.clear();
  show_gallery();
  folder ? gallery_->visit(wanted) : gallery_->visit_first();
}

void ViewerWindow::show_gallery() {
  task_.cancel();
  reading_ = false;
  Ntk::remove_timeout(on_next, this);
  if (fullscreen_active()) fullscreen_off();
  canvas_->hide();
  text_->hide();
  for (const auto *keys : {&left_, &right_})
    for (N_Button *key : *keys) key->hide();
  gallery_->show();
  if (!file_.empty()) gallery_->visit(file_.parent_path(), file_);
  picture_.reset();
  gallery_->use();
  tell();
}

void ViewerWindow::show_picture() {
  if (!in_gallery() && canvas_->visible()) return;
  gallery_->hide();
  canvas_->show();
  text_->show();
  for (const auto *keys : {&left_, &right_})
    for (N_Button *key : *keys) key->show();
  take_focus();
}

void ViewerWindow::only(std::vector<fs::path> files) {
  chosen_ = std::move(files);
  if (!chosen_.empty()) show_file(chosen_.front());
}

void ViewerWindow::show_file(const fs::path &file) {
  show_picture();
  file_ = file;
  quarters_ = 0;
  read();
}

// The last one stays until the next one is there, so nothing flickers.
void ViewerWindow::read() {
  task_.cancel();
  reading_ = true;
  tell();
  task_ = N_Task::run([file = file_, quarters = quarters_] { return Picture::read(file, quarters); },
                      [this](std::shared_ptr<Picture> picture) {
                        reading_ = false;
                        picture_ = std::move(picture);
                        if (picture_) view_.picture(picture_->w(), picture_->h());
                        tell();
                        canvas_->redraw();
                        move_on();
                      }, this);
}

void ViewerWindow::step(int by) {
  if (file_.empty()) return;
  const fs::path next = neighbour(all(), file_, by);
  if (!next.empty() && next != file_) show_file(next);
}

void ViewerWindow::turn(int quarters) {
  if (!picture_) return;
  quarters_ = (quarters_ + quarters + 4) % 4;
  read();
}

void ViewerWindow::zoom(double factor) {
  if (!picture_) return;
  view_.zoom_to(view_.zoom() * factor);
  tell();
  canvas_->redraw();
}

void ViewerWindow::toggle_full() {
  if (fullscreen_active()) fullscreen_off();
  else fullscreen();
}

void ViewerWindow::to_trash() {
  if (file_.empty()) return;
  const fs::path gone = file_;
  const fs::path next = neighbour(all(), gone, 1);
  if (const int error = nde::move_to_trash(gone, nde::data_folders().front())) {
    n_alert(_("\"%s\" can't be moved to the trash: %s"), nde::printable(gone.filename().string()).c_str(), std::strerror(error));
    return;
  }
  std::erase(chosen_, gone);
  if (!next.empty() && next != gone) return show_file(next);
  const fs::path folder = gone.parent_path();
  file_.clear();
  show_gallery();
  gallery_->visit(folder);
}

void ViewerWindow::as_background(const fs::path &file) { settings_.set(nde::kWallpaper, file.string()); }

void ViewerWindow::show_in_files(const fs::path &file) {
  if (nde::has_program("nexo-files") && nde::launch({"nexo-files", "--", file.string()}, {}) == 0) return;
  std::error_code error;
  apps_.load(nde::data_folders(), nde::AppContext::from_environment());
  nde::open_file(apps_, fs::is_directory(file, error) ? file : file.parent_path(), "inode/directory");
}

void ViewerWindow::ask_for_file() {
  nde::FileQuestion question;
  question.title = _("Open pictures");
  question.several = true;
  question.filters = {{_("Pictures"), {"type:image/*"}}, {_("All files"), {}}};
  for (const std::string_view ending : endings()) question.filters[0].rules.push_back("*" + std::string(ending));
  question.where = in_gallery() ? gallery_->folder() : file_;
  question.parent = nde::id_of(*this);
  file_window_ = nde::ask_for_files(question, [this](const nde::FileAnswer &answer, bool worked) {
    const auto old = std::move(file_window_);
    if (!worked) n_alert("%s", _("The file manager can't be started."));
    else if (answer.files.size() == 1) open(answer.files[0]);
    else if (!answer.files.empty()) only(answer.files);
  });
}

void ViewerWindow::add_open_with(nde::Menu &menu, const fs::path &file) {
  apps_.load(nde::data_folders(), nde::AppContext::from_environment());
  nde::add_open_with(menu, apps_, types_, {.type = types_.type_by_name(file), .files = {file}, .without = kOwnEntry, .program = "nexo-viewer"});
}

void ViewerWindow::edit(const fs::path &file) {
  if (const int error = nde::launch({kEditor, "--edit=" + file.string()}, {})) n_alert(_("\"%s\" can't be started: %s"), kEditor, std::strerror(error));
}

void ViewerWindow::open_menu(int x, int y) {
  nde::Menu menu;
  menu.add(_("All pictures in this folder"), "view-grid-symbolic", [this] { show_gallery(); });
  menu.add(_("Open…"), "document-open-symbolic", [this] { ask_for_file(); });
  if (!file_.empty()) {
    add_open_with(menu, file_);
    if (nde::has_program(kEditor)) menu.add(_("Edit the picture…"), "document-edit-symbolic", [this] { edit(file_); });
    menu.add(_("Show in its folder"), "folder-open-symbolic", [this] { show_in_files(file_); });
    if (picture_ && settings_.available()) menu.add(_("Use as background"), "preferences-desktop-wallpaper-symbolic", [this] { as_background(file_); });
    menu.divider();
    menu.add(_("Move to the trash"), "user-trash-symbolic", [this] { to_trash(); });
    menu.divider();
  }
  if (settings_.available()) {
    const std::string ground = settings_.text(nde::kViewerGround);
    menu.begin(_("Behind the picture"), nullptr);
    for (const auto &[value, name] : {std::pair{"theme", _("As the theme")}, {"light", _("White")}, {"dark", _("Dark")}, {"checks", _("Checkered")}})
      menu.add_check(name, ground == value, [this, value] { settings_.set(nde::kViewerGround, std::string(value)); });
    menu.end();
  }
  menu.add_check(_("Full screen"), fullscreen_active() != 0, [this] { toggle_full(); });
  menu.show_at(x, y, 1, 1);
}

void ViewerWindow::tell() {
  if (in_gallery()) return copy_label(gallery_->folder().empty() ? _("Pictures") : shown_name(gallery_->folder()).c_str());
  std::string name;
  if (!file_.empty()) name = nde::printable(file_.filename().string());
  copy_label((name.empty() ? std::string(_("Pictures")) : name).c_str());
  if (!name.empty()) {
    const std::vector<fs::path> pictures = all();
    const auto it = std::ranges::find(pictures, file_);
    if (it != pictures.end() && pictures.size() > 1)
      name = std::to_string(it - pictures.begin() + 1) + " / " + std::to_string(pictures.size()) + "   " + name;
    if (picture_ && !reading_ && !picture_->is_drawing())
      name += "   " + std::to_string(picture_->w()) + " × " + std::to_string(picture_->h());
  }
  text_->copy_label(name.c_str());
  size_->copy_label(picture_ ? (std::to_string(std::lround(view_.zoom() * 100)) + "%").c_str() : "");
  for (std::size_t i = 0; i < right_.size(); ++i) {
    const bool always = i + 2 >= right_.size();  // the whole screen, and the menu
    const bool trash = i + 3 == right_.size();
    if (always || (trash && !file_.empty()) || picture_) right_[i]->activate();
    else right_[i]->deactivate();
  }
}

bool ViewerWindow::press_key() {
  const int key = Ntk::event_key();
  const bool control = Ntk::event_state(NTK_CTRL) != 0;
  if (in_gallery()) {
    if (gallery_->press_key()) return true;
    const bool closes = key == NTK_Escape || (control && (key == 'w' || key == 'q'));
    if (closes) hide();
    else if (control && key == 'o') ask_for_file();
    else if (key == NTK_F + 11) toggle_full();
    else return false;
    return true;
  }
  if (Ntk::event_state(NTK_ALT | NTK_META)) return false;
  if (control) {
    if (key == 'o') ask_for_file();
    else if (key == 'w' || key == 'q') hide();
    else return false;
    return true;
  }
  switch (key) {
    case NTK_Right: case NTK_Down: case NTK_Page_Down: case ' ': step(1); return true;
    case NTK_Left: case NTK_Up: case NTK_Page_Up: case NTK_BackSpace: step(-1); return true;
    case '+': case '=': case NTK_KP + '+': zoom(kStep); return true;
    case '-': case NTK_KP + '-': zoom(1 / kStep); return true;
    case '0': case NTK_KP + '0':
      view_.fit();
      tell();
      canvas_->redraw();
      return true;
    case '1': case NTK_KP + '1': zoom(1 / view_.zoom()); return true;
    case 'r': turn(Ntk::event_state(NTK_SHIFT) ? -1 : 1); return true;
    case 'g': show_gallery(); return true;
    case 'f': case NTK_F + 11: toggle_full(); return true;
    case NTK_Delete: to_trash(); return true;
    case NTK_Escape:
      if (fullscreen_active()) toggle_full();
      else if (from_gallery_) show_gallery();
      else hide();
      return true;
    default: return false;
  }
}

int ViewerWindow::handle(int event) {
  if (event == NTK_FOCUS || event == NTK_UNFOCUS) return 1;
  if ((event == NTK_KEYBOARD || event == NTK_SHORTCUT) && press_key()) return 1;
  if (event == NTK_FULLSCREEN) {
    place();
    tell();
    redraw();
  }
  return N_Double_Window::handle(event);
}

}  // namespace nexo
