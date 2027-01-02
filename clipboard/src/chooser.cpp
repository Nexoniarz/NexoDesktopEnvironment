// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "chooser.hpp"

#include <NTK/N_Box.H>
#include <NTK/N_Button.H>
#include <NTK/N_PNG_Image.H>
#include <NTK/N_Relief.H>
#include <NTK/N_Scroll.H>
#include <NTK/N_Theme.H>
#include <NTK/Ntk.H>
#include <NTK/n_draw.H>
#include <NTK/platform.H>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

#include "apps.hpp"
#include "file_work.hpp"
#include "history_names.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "look.hpp"
#include "mime.hpp"
#include "text.hpp"
#include "x11.hpp"

namespace nde {

namespace {

constexpr int kWidth = 400, kHeight = 520, kEdge = 12, kGap = 8, kKey = 34, kBar = 16;
constexpr int kPad = 12, kLine = 20, kFoot = 20, kPictureHeight = 110, kCross = 24, kIcon = 32;
constexpr const char *kWindowSelection = "_NEXO_CLIPBOARD_WINDOW";  // owned by the one that is open
constexpr std::size_t kMostLines = 3, kMostEntries = 100;

Message question(const char *method) {
  Message m = method_call(kHistoryService, kHistoryPath, kHistoryService, method);
  if (m) dbus_message_set_auto_start(m.get(), 0);
  return m;
}
Message question(const char *method, dbus_uint32_t id) {
  Message m = question(method);
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
  return m;
}

std::string ago_text(std::int64_t seconds) {
  constexpr std::int64_t kMinute = 60, kHour = 3600, kMost = 1'000'000;
  if (seconds < kMinute) return _("Just now");
  if (seconds < kHour) {
    const auto minutes = static_cast<int>(seconds / kMinute);
    return format(ngettext("%d minute ago", "%d minutes ago", static_cast<unsigned long>(minutes)), minutes);
  }
  const auto hours = static_cast<int>(std::min(seconds / kHour, kMost));
  return format(ngettext("%d hour ago", "%d hours ago", static_cast<unsigned long>(hours)), hours);
}

// The first lines with something in them, without the room before them.
std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  for (std::size_t at = 0; at < text.size() && out.size() < kMostLines;) {
    const std::size_t end = std::min(text.find('\n', at), text.size());
    std::string line = text.substr(at, end - at);
    line.erase(0, std::min(line.find_first_not_of(" \t\r"), line.size()));
    if (!line.empty()) out.push_back(std::move(line));
    at = end + 1;
  }
  return out;
}

std::vector<std::string> names_of_files(const std::vector<std::filesystem::path> &files) {
  std::vector<std::string> out;
  for (const auto &file : files) {
    if (out.size() + 1 == kMostLines && files.size() > kMostLines) {
      const auto more = static_cast<int>(files.size() - out.size());
      out.push_back(format(ngettext("and %d more", "and %d more", static_cast<unsigned long>(more)), more));
      break;
    }
    out.push_back(printable(file.filename().string()));
  }
  return out;
}

// The folder they are in, with "~" for that of the user.
std::string place_of_files(const std::vector<std::filesystem::path> &files) {
  if (files.empty()) return {};
  const std::filesystem::path folder = files.front().parent_path();
  if (std::ranges::any_of(files, [&folder](const auto &file) { return file.parent_path() != folder; })) return _("In several folders");
  std::string text = folder.string();
  if (const char *home = std::getenv("HOME"); home && home[0] == '/' && home[1] != '\0') {
    const std::string whole(home);
    if (text == whole || text.starts_with(whole + '/')) text.replace(0, whole.size(), "~");
  }
  return printable(text);
}

// Says what it is, as a text with the name of a file looks like the file.
std::string kind_text(const std::string &kind, std::size_t files) {
  if (kind == kKindPicture) return _("Picture");
  if (kind != kKindFiles) return _("Text");
  const auto count = static_cast<int>(files);
  return format(ngettext("%d file or folder", "%d files and folders", files), count);
}

}  // namespace

class Chooser::Card : public N_Widget {
 public:
  Card(int x, int y, int w, Chooser &owner, std::size_t index) : N_Widget(x, y, w, 10), owner_(owner), index_(index) {
    const Entry &e = entry();
    const auto files = e.kind == kKindFiles ? files_from_addresses(e.text) : std::vector<std::filesystem::path>();
    files_ = !files.empty();
    if (e.kind != kKindPicture) lines_ = files_ ? names_of_files(files) : lines_of(e.text);
    place_ = place_of_files(files);
    kind_ = kind_text(files_ || e.kind != kKindFiles ? e.kind : kKindText, files.size());
    if (lines_.empty() && e.kind != kKindPicture) lines_.push_back(printable(e.text));
    size(w, 2 * kPad + kFoot + (e.kind == kKindPicture ? kPictureHeight : (static_cast<int>(lines_.size()) + (files_ ? 1 : 0)) * kLine));
    copy_label((lines_.empty() ? std::string(_("Picture")) : lines_[0]).c_str());  // what screen readers say
  }

  int handle(int event) override {
    switch (event) {
      case NTK_ENTER: case NTK_LEAVE: case NTK_MOVE: redraw(); return 1;
      case NTK_PUSH: return 1;
      case NTK_RELEASE:
        if (!Ntk::event_inside(this)) return 1;
        if (on_cross()) owner_.forget(index_);
        else owner_.choose(index_, on_places() ? "ChooseLocations" : "Choose");
        return 1;
      default: return N_Widget::handle(event);
    }
  }

 protected:
  void draw() override {
    const Entry &e = entry();
    const bool over = Ntk::belowmouse() == this;
    n_rectf(x(), y(), w(), h(), N_Relief::color(RELIEF_PLANE));
    const int radius = N_Relief::radius(RELIEF_RADIUS_KEY);
    N_Theme::fill_rounded(x(), y(), w(), h(), radius, N_Relief::color(owner_.current_ == index_ ? RELIEF_CHOSEN : over ? RELIEF_KEY_HOVER : RELIEF_KEY));
    const int indent = files_ ? kIcon + kPad : 0;
    const int left = x() + kPad + indent, room = w() - 2 * kPad - indent;
    int at = y() + kPad;
    if (files_) draw_icon(e);
    if (e.kind == kKindPicture) {
      if (e.picture) {
        e.picture->scale(room, kPictureHeight, 1, 1);
        e.picture->draw(x() + kPad, at);
      }
      at += kPictureHeight;
    }
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_BODY).size);
    n_color(N_Relief::color(e.gone ? RELIEF_TEXT_SECONDARY : RELIEF_TEXT));
    for (const std::string &line : lines_) {
      n_draw(shortened(line, room).c_str(), left, at, room, kLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
      at += kLine;
    }
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    n_color(N_Relief::color(RELIEF_TEXT_SECONDARY));
    if (files_) {
      // The end of a long one says more than its start.
      n_draw(shortened_in_front(place_, room).c_str(), left, at, room, kLine, NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE, nullptr, 0);
      at += kLine;
    }
    const std::string foot = kind_ + " · " + (e.gone ? std::string(_("no longer there")) : ago_text(e.ago));
    n_draw(foot.c_str(), left, at + 2, over && files_ ? places_x() - kGap - left : room, kFoot,
           NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE | NTK_ALIGN_CLIP, nullptr, 0);
    if (!over) return;
    if (files_) draw_places();
    if (on_cross()) N_Theme::fill_rounded(cross_x(), cross_y(), kCross, kCross, kCross / 4.0, N_Relief::color(RELIEF_WELL));
    n_color(N_Relief::color(on_cross() ? RELIEF_TEXT_DANGER : RELIEF_TEXT_SECONDARY));
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_LG).size);
    n_draw("×", cross_x(), cross_y(), kCross, kCross, NTK_ALIGN_CENTER, nullptr, 0);
  }

 private:
  const Entry &entry() const { return owner_.all_[index_]; }
  void draw_icon(const Entry &e) const {
    for (const std::string &name : e.icons)
      if (N_Image *icon = find_icon(name, kIcon)) return icon->draw(x() + kPad + (kIcon - icon->w()) / 2, y() + kPad + (kIcon - icon->h()) / 2);
  }
  // The button for where they are, as text.
  void draw_places() const {
    if (on_places()) N_Theme::fill_rounded(places_x(), cross_y(), places_width(), kCross, kCross / 4.0, N_Relief::color(RELIEF_WELL));
    n_color(N_Relief::color(on_places() ? RELIEF_TEXT : RELIEF_TEXT_SECONDARY));
    n_draw(places_text(), places_x(), cross_y(), places_width(), kCross, NTK_ALIGN_CENTER, nullptr, 0);
  }
  static const char *places_text() { return _("Location as text"); }
  static int places_width() {
    n_font(NTK_HELVETICA, N_Relief::type(RELIEF_TYPE_CAPTION).size);
    return static_cast<int>(n_width(places_text())) + 2 * kGap;
  }
  int places_x() const { return cross_x() - 4 - places_width(); }
  bool on_places() const { return files_ && Ntk::event_inside(places_x(), cross_y(), places_width(), kCross) != 0; }
  int cross_x() const { return x() + w() - kCross - 4; }
  int cross_y() const { return y() + h() - kCross - 4; }
  bool on_cross() const { return Ntk::event_inside(cross_x(), cross_y(), kCross, kCross) != 0; }

  Chooser &owner_;
  std::size_t index_;
  std::vector<std::string> lines_;
  std::string place_, kind_;
  bool files_ = false;
};

Chooser::Chooser()
    : N_Double_Window(kWidth, kHeight), settings_([this] {
        refill();
        redraw();
      }) {
  xclass("nexo-clipboard");
  copy_label(_("Clipboard"));
  border(0);
  color(N_Relief::color(RELIEF_PLANE));
  title_ = new N_Box(kEdge, kEdge, kWidth - 2 * kEdge, kKey);
  title_->copy_label(_("Clipboard"));
  title_->align(NTK_ALIGN_LEFT | NTK_ALIGN_INSIDE);
  title_->labelfont(NTK_HELVETICA_BOLD);
  title_->labelsize(N_Relief::type(RELIEF_TYPE_LG).size);
  constexpr int kClearWidth = 130, kOnWidth = 200;
  clear_ = new N_Button(kWidth - kEdge - kClearWidth, kEdge, kClearWidth, kKey);
  clear_->copy_label(_("Forget all"));
  clear_->visible_focus(0);
  clear_->on([this] {
    if (bus_) bus_->call(question("Clear"), [](DBusMessage *) {});
  });
  const int top = 2 * kEdge + kKey;
  list_ = new N_Scroll(kEdge, top, kWidth - kEdge - 4, kHeight - top - kEdge);
  list_->type(N_Scroll::VERTICAL);
  list_->box(NTK_FLAT_BOX);
  list_->color(N_Relief::color(RELIEF_PLANE));
  list_->end();
  nothing_ = new N_Box(2 * kEdge, top, kWidth - 4 * kEdge, 120);
  nothing_->align(NTK_ALIGN_CENTER | NTK_ALIGN_INSIDE | NTK_ALIGN_WRAP);
  nothing_->labelcolor(N_Relief::color(RELIEF_TEXT_SECONDARY));
  turn_on_ = new N_Button((kWidth - kOnWidth) / 2, top + 130, kOnWidth, kKey);
  turn_on_->copy_label(_("Switch it on"));
  turn_on_->visible_focus(0);
  turn_on_->on([this] { settings_.set(kClipboardHistory, true); });
  end();
  resizable(nullptr);
  try {
    bus_ = std::make_unique<DBus>(DBUS_BUS_SESSION, [this](DBusMessage *m) {
      if (!dbus_message_is_signal(m, kHistoryService, "Changed")) return false;
      load();
      return true;
    });
    const std::string service = kHistoryService;
    bus_->listen("type='signal',sender='" + service + "',interface='" + service + "'");
  } catch (const std::runtime_error &) {
    std::fputs("nexo-clipboard: there is no session bus\n", stderr);
  }
  refill();
  load();
}

Chooser::~Chooser() {
  for (N_Task &task : tasks_) task.cancel();
}

bool Chooser::close_other() {
  const Window other = XGetSelectionOwner(n_display, XInternAtom(n_display, kWindowSelection, False));
  if (other == None) return false;
  XEvent event{};
  event.xclient.type = ClientMessage;
  event.xclient.window = other;
  event.xclient.message_type = XInternAtom(n_display, "WM_PROTOCOLS", False);
  event.xclient.format = 32;
  event.xclient.data.l[0] = static_cast<long>(XInternAtom(n_display, "WM_DELETE_WINDOW", False));
  XSendEvent(n_display, other, False, NoEventMask, &event);
  XFlush(n_display);
  return true;
}

void Chooser::open() {
  int x = 0, y = 0, area_x = 0, area_y = 0, area_w = 0, area_h = 0;
  Ntk::get_mouse(x, y);
  Ntk::screen_work_area(area_x, area_y, area_w, area_h, Ntk::screen_num(x, y));
  // In the middle of the screen in use, so it is always at the same place.
  position(area_x + std::max((area_w - w()) / 2, 0), area_y + std::max((area_h - h()) / 2, 0));
  show();
  wait_for_expose();
  round_window(*this, N_Relief::radius(RELIEF_RADIUS_PLANE), Height::Window);
  XSetSelectionOwner(n_display, XInternAtom(n_display, kWindowSelection, False), n_xid(this), CurrentTime);
  // It is gone in a moment, and has no place among the programs.
  const X11 x11;
  constexpr std::uint32_t kAdd = 1, kFromProgram = 1;
  x11.ask(static_cast<xcb_window_t>(n_xid(this)), x11.atom("_NET_WM_STATE"),
          {kAdd, x11.atom("_NET_WM_STATE_SKIP_TASKBAR"), x11.atom("_NET_WM_STATE_SKIP_PAGER"), kFromProgram, 0});
  xcb_flush(x11.conn());
  take_focus();
}

void Chooser::load() {
  if (bus_) bus_->call(question("List"), [this](DBusMessage *answer) { read(answer); });
}

void Chooser::read(DBusMessage *answer) {
  std::vector<Entry> before = std::move(all_);
  all_.clear();
  there_ = answer != nullptr;
  DBusMessageIter it, array;
  const std::string expected = std::string("a") + kHistoryEntry;
  if (answer && dbus_message_has_signature(answer, expected.c_str()) && dbus_message_iter_init(answer, &it)) {
    dbus_message_iter_recurse(&it, &array);
    for (; dbus_message_iter_get_arg_type(&array) == DBUS_TYPE_STRUCT && all_.size() < kMostEntries; dbus_message_iter_next(&array)) {
      DBusMessageIter field;
      dbus_message_iter_recurse(&array, &field);
      Entry e;
      e.id = read_basic<dbus_uint32_t>(&field, DBUS_TYPE_UINT32).value_or(0);
      dbus_message_iter_next(&field);
      e.kind = read_string(&field);
      dbus_message_iter_next(&field);
      e.ago = read_basic<dbus_int64_t>(&field, DBUS_TYPE_INT64).value_or(0);
      dbus_message_iter_next(&field);
      e.text = read_string(&field);
      if (const auto was = std::ranges::find(before, e.id, &Entry::id); was != before.end()) {
        e.picture = was->picture;
        e.asked = was->asked;
        e.icons = was->icons;
        e.gone = was->gone;
      }
      all_.push_back(std::move(e));
    }
  }
  refill();
  look_for_pictures();
  look_at_files();
}

void Chooser::refill() {
  current_ = std::min(current_, all_.empty() ? 0 : all_.size() - 1);
  const int scrolled = list_->yposition();
  list_->scroll_to(0, 0);
  list_->clear();
  cards_.clear();
  list_->begin();
  int y = list_->y();
  for (std::size_t i = 0; i < all_.size(); ++i) {
    cards_.push_back(new Card(list_->x(), y, list_->w() - kBar, *this, i));
    y += cards_.back()->h() + kGap;
  }
  list_->end();
  list_->scroll_to(0, std::clamp(scrolled, 0, std::max(y - kGap - list_->y() - list_->h(), 0)));
  const bool off = settings_.available() && !settings_.on(kClipboardHistory);
  nothing_->copy_label(off                      ? _("The history of the clipboard is switched off.")
                       : !there_ || !settings_.available() ? _("The program that keeps the clipboard doesn't answer.")
                                                : _("What you copy will be here. Passwords from password managers never are."));
  const auto show_if = [](N_Widget *widget, bool shown) {
    if (shown) widget->show();
    else widget->hide();
  };
  show_if(nothing_, all_.empty());
  show_if(turn_on_, all_.empty() && off);
  show_if(clear_, !all_.empty());
  show_if(list_, !all_.empty());
  redraw();
}

void Chooser::look_for_pictures() {
  for (Entry &e : all_) {
    if (e.kind != kKindPicture || e.asked) continue;
    e.asked = true;
    bus_->call(question("Picture", e.id), [this, id = e.id](DBusMessage *answer) {
      const std::uint8_t *bytes = nullptr;
      int length = 0;
      if (!answer || !dbus_message_has_signature(answer, "ay") ||
          !dbus_message_get_args(answer, nullptr, DBUS_TYPE_ARRAY, DBUS_TYPE_BYTE, &bytes, &length, DBUS_TYPE_INVALID) || length <= 0)
        return;
      tasks_.push_back(N_Task::run(
          [file = std::vector<std::uint8_t>(bytes, bytes + length)]() -> std::shared_ptr<N_RGB_Image> {
            const N_PNG_Image whole(nullptr, file.data(), static_cast<int>(file.size()));
            if (whole.fail() || whole.w() <= 0 || whole.h() <= 0) return nullptr;
            // Twice as large as here, for screens with a scale.
            const double factor = std::min({2.0 * kWidth / whole.w(), 2.0 * kPictureHeight / whole.h(), 1.0});
            std::unique_ptr<N_Image> small(whole.copy(std::max(static_cast<int>(whole.w() * factor), 1), std::max(static_cast<int>(whole.h() * factor), 1)));
            return std::shared_ptr<N_RGB_Image>(dynamic_cast<N_RGB_Image *>(small.release()));
          },
          [this, id](const std::shared_ptr<N_RGB_Image> &picture) {
            const auto it = std::ranges::find(all_, id, &Entry::id);
            if (it != all_.end()) it->picture = picture;
            redraw();
          },
          this));
    });
  }
}

// On another thread: a disk may be slow, or a server gone.
void Chooser::look_at_files() {
  struct Seen {
    std::uint32_t id = 0;
    std::filesystem::path file;
    std::vector<std::string> icons;
    bool gone = false;
  };
  std::vector<Seen> wanted;
  for (Entry &e : all_) {
    if (e.kind != kKindFiles || e.asked) continue;
    e.asked = true;
    if (auto files = files_from_addresses(e.text); !files.empty()) wanted.push_back({.id = e.id, .file = std::move(files.front()), .icons = {}});
  }
  if (wanted.empty()) return;
  tasks_.push_back(N_Task::run(
      [wanted = std::move(wanted)]() mutable {
        MimeTypes mime;
        mime.load(data_folders());
        for (Seen &seen : wanted) {
          std::error_code error;
          const auto status = std::filesystem::status(seen.file, error);
          seen.gone = status.type() == std::filesystem::file_type::not_found;
          seen.icons = mime.icons_of(std::filesystem::is_directory(status) ? "inode/directory" : mime.type_by_name(seen.file));
        }
        return wanted;
      },
      [this](const std::vector<Seen> &all) {
        for (const Seen &seen : all) {
          const auto it = std::ranges::find(all_, seen.id, &Entry::id);
          if (it == all_.end()) continue;
          it->icons = seen.icons;
          it->gone = seen.gone;
        }
        redraw();
      },
      this));
}

void Chooser::choose(std::size_t index, const char *method) {
  if (index >= all_.size() || !bus_) return;
  Message m = question(method);
  const dbus_uint32_t id = all_[index].id, time = static_cast<dbus_uint32_t>(n_event_time);
  if (m) dbus_message_append_args(m.get(), DBUS_TYPE_UINT32, &id, DBUS_TYPE_UINT32, &time, DBUS_TYPE_INVALID);
  bus_->call(std::move(m), [this](DBusMessage *) { hide(); });
}

void Chooser::forget(std::size_t index) {
  if (index < all_.size() && bus_) bus_->call(question("Forget", all_[index].id), [](DBusMessage *) {});
}

void Chooser::step(int by) {
  if (cards_.empty()) return;
  current_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(current_) + by, 0, std::ssize(cards_) - 1));
  const Card &card = *cards_[current_];
  const int above = list_->y() - card.y(), below = card.y() + card.h() - list_->y() - list_->h();
  if (above > 0) list_->scroll_to(0, list_->yposition() - above);
  else if (below > 0) list_->scroll_to(0, list_->yposition() + below);
  list_->redraw();
}

bool Chooser::press_key() {
  constexpr int kPage = 4, kAll = static_cast<int>(kMostEntries);
  switch (Ntk::event_key()) {
    case NTK_Escape: hide(); return true;
    case NTK_Up: step(-1); return true;
    case NTK_Down: step(1); return true;
    case NTK_Page_Up: step(-kPage); return true;
    case NTK_Page_Down: step(kPage); return true;
    case NTK_Home: step(-kAll); return true;
    case NTK_End: step(kAll); return true;
    case NTK_Enter: case NTK_KP_Enter: choose(current_, Ntk::event_shift() && current_ < all_.size() && all_[current_].kind == kKindFiles ? "ChooseLocations" : "Choose"); return true;
    case NTK_Delete: forget(current_); return true;
    default: return false;
  }
}

int Chooser::handle(int event) {
  if (event == NTK_FOCUS) return 1;
  if (event == NTK_UNFOCUS) {
    // Not when only a shortcut was pressed, which takes the keyboard for a moment.
    Window focused = None;
    int revert = 0;
    XGetInputFocus(n_display, &focused, &revert);
    if (focused != n_xid(this)) hide();
    return 1;
  }
  if (event == NTK_KEYBOARD && press_key()) return 1;
  return N_Double_Window::handle(event);
}

}  // namespace nde
