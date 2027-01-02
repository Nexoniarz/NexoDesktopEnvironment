// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
#include "tasks.hpp"

#include "window_pictures.hpp"

#include <NTK/Ntk.H>
#include <NTK/platform.H>

#include <algorithm>
#include <utility>
#include <cstdlib>

namespace nde {

namespace {
constexpr std::uint32_t kMaxWindows = 4096;
constexpr std::uint32_t kMaxAtoms = 64;
constexpr std::uint32_t kMaxIcon = 1024 * 1024;    // pixels of all sizes together
constexpr std::uint32_t kMaxIconSide = 512;
constexpr double kGather = 0.02;                   // seconds; changes come in groups

bool contains(const std::vector<std::uint32_t> &list, std::uint32_t value) {
  return std::ranges::find(list, value) != list.end();
}
}  // namespace

Tasks::Tasks(std::function<void()> changed, std::function<void()> lost,
             std::function<void()> start,
             std::function<void()> quick)
    : changed_(std::move(changed)), lost_(std::move(lost)), start_(std::move(start)),
      quick_(std::move(quick)) {
  if (!x_.ok()) return;
  a_ = {.client_list = x_.atom("_NET_CLIENT_LIST"),
        .active = x_.atom("_NET_ACTIVE_WINDOW"),
        .state = x_.atom("_NET_WM_STATE"),
        .type = x_.atom("_NET_WM_WINDOW_TYPE"),
        .name = x_.atom("_NET_WM_NAME"),
        .utf8 = x_.atom("UTF8_STRING"),
        .desktop_file = x_.atom("_KDE_NET_WM_DESKTOP_FILE"),
        .gtk_id = x_.atom("_GTK_APPLICATION_ID"),
        .icon = x_.atom("_NET_WM_ICON"),
        .change_state = x_.atom("WM_CHANGE_STATE"),
        .close = x_.atom("_NET_CLOSE_WINDOW"),
        .showing = x_.atom("_NET_SHOWING_DESKTOP"),
        .skip = x_.atom("_NET_WM_STATE_SKIP_TASKBAR"),
        .attention = x_.atom("_NET_WM_STATE_DEMANDS_ATTENTION"),
        .hidden = x_.atom("_NET_WM_STATE_HIDDEN"),
        .dock = x_.atom("_NET_WM_WINDOW_TYPE_DOCK"),
        .desktop = x_.atom("_NET_WM_WINDOW_TYPE_DESKTOP"),
        .notification = x_.atom("_NET_WM_WINDOW_TYPE_NOTIFICATION"),
        .start = x_.atom("_NEXO_START"),
        .fullscreen = x_.atom("_NET_WM_STATE_FULLSCREEN"),
        .in_front = x_.atom("_NEXO_IN_FRONT"),
        .maximized_x = x_.atom("_NET_WM_STATE_MAXIMIZED_HORZ"),
        .maximized_y = x_.atom("_NET_WM_STATE_MAXIMIZED_VERT"),
        .workspace = x_.atom("_NET_WM_DESKTOP"),
        .current_workspace = x_.atom("_NET_CURRENT_DESKTOP"),
        .extents = x_.atom("_NET_FRAME_EXTENTS"),
        .move_resize = x_.atom("_NET_MOVERESIZE_WINDOW"),
        .workspace_count = x_.atom("_NET_NUMBER_OF_DESKTOPS"),
        .workspace_names = x_.atom("_NET_DESKTOP_NAMES"),
        .stacking = x_.atom("_NET_CLIENT_LIST_STACKING")};
  const std::uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_change_window_attributes(x_.conn(), x_.root(), XCB_CW_EVENT_MASK, &mask);
  // NexoWM sends the key to whoever owns this.
  const xcb_window_t owner = xcb_generate_id(x_.conn());
  xcb_create_window(x_.conn(), 0, owner, x_.root(), -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, 0, nullptr);
  xcb_set_selection_owner(x_.conn(), owner, a_.start, XCB_CURRENT_TIME);
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_readable, this);
  read_list();
  drain();
}

Tasks::~Tasks() {
  Ntk::remove_timeout(on_changed, this);
  Ntk::remove_timeout(on_start, this);
  Ntk::remove_timeout(on_quick, this);
  Ntk::remove_fd(xcb_get_file_descriptor(x_.conn()));
}

void Tasks::on_readable(int, void *data) {
  auto *self = static_cast<Tasks *>(data);
  self->drain();
  if (!self->x_.ok()) {
    Ntk::remove_fd(xcb_get_file_descriptor(self->x_.conn()));
    self->lost_();
  }
}

// Also needed after every question to the server: the answer may have come
// behind events, which then don't wake the event loop any more.
void Tasks::drain() {
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())}) {
    const int type = event->response_type & 0x7F;
    if (type == XCB_PROPERTY_NOTIFY)
      handle(*reinterpret_cast<const xcb_property_notify_event_t *>(event.get()));
    else if (type == XCB_CONFIGURE_NOTIFY || type == XCB_MAP_NOTIFY || type == XCB_UNMAP_NOTIFY)
      announce();
    else if (type == XCB_CLIENT_MESSAGE &&
             reinterpret_cast<const xcb_client_message_event_t *>(event.get())->type == a_.start) {
      constexpr std::uint32_t kQuickSettings = 1;  // as NexoWM's actions.cpp has it
      const std::uint32_t *data =
          reinterpret_cast<const xcb_client_message_event_t *>(event.get())->data.data32;
      const bool quick = data[0] == kQuickSettings;
      asked_at_ = data[1];
      Ntk::add_timeout(0, quick ? on_quick : on_start, this);  // not while events are read
    }
  }
}

void Tasks::handle(const xcb_property_notify_event_t &event) {
  if (event.window == x_.root()) {
    if (event.atom == a_.client_list || event.atom == a_.active) read_list();
    if (event.atom == a_.current_workspace || event.atom == a_.workspace_count || (follows_places_ && event.atom == a_.showing)) announce();
    return;
  }
  const auto it = std::ranges::find(tasks_, event.window, &Task::window);
  if (it == tasks_.end()) return;
  for (const xcb_atom_t atom :
       {a_.state, a_.type, a_.name, a_.desktop_file, a_.gtk_id, a_.icon,
        static_cast<xcb_atom_t>(XCB_ATOM_WM_NAME), static_cast<xcb_atom_t>(XCB_ATOM_WM_CLASS)})
    if (event.atom == atom) {
      read(*it);
      announce();
      return;
    }
}

void Tasks::read_list() {
  const auto list = x_.values(x_.root(), a_.client_list, XCB_ATOM_WINDOW, kMaxWindows);
  std::erase_if(tasks_, [&](const Task &t) { return !contains(list, t.window); });
  for (const xcb_window_t w : list) {
    if (std::ranges::find(tasks_, w, &Task::window) != tasks_.end()) continue;
    listen(w);
    Task task;
    task.window = w;
    read(task);
    tasks_.push_back(std::move(task));
  }
  const auto active = x_.values(x_.root(), a_.active, XCB_ATOM_WINDOW, 1);
  active_ = active.empty() ? static_cast<xcb_window_t>(XCB_WINDOW_NONE) : active[0];
  announce();
}

void Tasks::read(Task &task) {
  const xcb_window_t w = task.window;
  const auto state = x_.values(w, a_.state, XCB_ATOM_ATOM, kMaxAtoms);
  const auto type = x_.values(w, a_.type, XCB_ATOM_ATOM, kMaxAtoms);
  task.skip = contains(state, a_.skip) || contains(type, a_.dock) || contains(type, a_.desktop) ||
              contains(type, a_.notification);
  task.attention = contains(state, a_.attention);
  task.hidden = contains(state, a_.hidden);
  task.title = x_.text(w, a_.name);
  if (task.title.empty()) task.title = x_.text(w, XCB_ATOM_WM_NAME);
  const X11::Class wm_class = x_.class_of(w);
  task.names = {x_.text(w, a_.desktop_file), wm_class.name, x_.text(w, a_.gtk_id),
                wm_class.instance};
}

void Tasks::listen(xcb_window_t w) const {
  // Window managers tell a window with such an event too when only its frame moves.
  const std::uint32_t mask =
      XCB_EVENT_MASK_PROPERTY_CHANGE | (follows_places_ ? std::uint32_t{XCB_EVENT_MASK_STRUCTURE_NOTIFY} : 0U);
  xcb_change_window_attributes(x_.conn(), w, XCB_CW_EVENT_MASK, &mask);
}

void Tasks::follow_places(bool on) {
  if (on == follows_places_) return;
  follows_places_ = on;
  for (const Task &task : tasks_) listen(task.window);
  xcb_flush(x_.conn());
}

bool Tasks::any_within(const Area &area) {
  struct Questions {
    xcb_get_window_attributes_cookie_t attributes;
    xcb_get_geometry_cookie_t geometry;
    xcb_translate_coordinates_cookie_t place;
  };
  xcb_connection_t *c = x_.conn();
  std::vector<std::pair<xcb_window_t, Questions>> asked;  // all at once, then the answers
  for (const Task &task : tasks_)
    if (!task.skip && !task.hidden)
      asked.push_back({task.window, {xcb_get_window_attributes(c, task.window), xcb_get_geometry(c, task.window),
                                     xcb_translate_coordinates(c, task.window, x_.root(), 0, 0)}});
  bool found = false;
  for (const auto &[w, q] : asked) {
    const Reply<xcb_get_window_attributes_reply_t> seen{xcb_get_window_attributes_reply(c, q.attributes, nullptr)};
    const Reply<xcb_get_geometry_reply_t> size{xcb_get_geometry_reply(c, q.geometry, nullptr)};
    const Reply<xcb_translate_coordinates_reply_t> at{xcb_translate_coordinates_reply(c, q.place, nullptr)};
    // Viewable is also what no minimized window is, nor one of another workspace.
    if (found || !seen || !size || !at || seen->map_state != XCB_MAP_STATE_VIEWABLE) continue;
    auto frame = x_.values(w, a_.extents, XCB_ATOM_CARDINAL, 4);  // left, right, top, bottom
    if (frame.size() != 4) frame = {0, 0, 0, 0};
    const auto edge = [&frame](std::size_t i) { return static_cast<int>(std::min(frame[i], 1000U)); };
    found = at->dst_x - edge(0) < area.x + area.w && at->dst_x + size->width + edge(1) > area.x &&
            at->dst_y - edge(2) < area.y + area.h && at->dst_y + size->height + edge(3) > area.y;
  }
  drain();
  return found;
}

void Tasks::announce() {
  if (announced_) return;
  announced_ = true;
  Ntk::add_timeout(kGather, on_changed, this);
}

void Tasks::on_changed(void *data) {
  auto *self = static_cast<Tasks *>(data);
  self->announced_ = false;
  self->changed_();
}

void Tasks::on_start(void *self) { static_cast<Tasks *>(self)->start_(); }

void Tasks::on_quick(void *self) { static_cast<Tasks *>(self)->quick_(); }

IconPixels Tasks::picture(xcb_window_t w, int most_width, int most_height) {
  if (!pictures_) pictures_ = std::make_unique<WindowPictures>(x_);
  IconPixels out = pictures_->take(w, most_width, most_height);
  drain();
  return out;
}

IconPixels Tasks::screen_picture(const Area &area, int most_width, int most_height) {
  if (!pictures_) pictures_ = std::make_unique<WindowPictures>(x_);
  IconPixels out = pictures_->screen(area, most_width, most_height);
  drain();
  return out;
}

IconPixels Tasks::icon(xcb_window_t w, int size) {
  // Several pictures: width, height, then the pixels as 0xAARRGGBB.
  const auto data = x_.values(w, a_.icon, XCB_ATOM_CARDINAL, kMaxIcon);
  drain();
  std::size_t best = data.size();
  long best_distance = 0;
  for (std::size_t i = 0; i + 2 < data.size();) {
    const std::uint32_t width = data[i], height = data[i + 1];
    if (width == 0 || height == 0 || width > kMaxIconSide || height > kMaxIconSide ||
        std::size_t{width} * height > data.size() - i - 2)
      break;
    // Rather too large than too small.
    const long difference = static_cast<long>(width) - size;
    const long distance = difference >= 0 ? difference : -difference * 4;
    if (best == data.size() || distance < best_distance) {
      best = i;
      best_distance = distance;
    }
    i += 2 + std::size_t{width} * height;
  }
  if (best == data.size()) return {};
  IconPixels out{static_cast<int>(data[best]), static_cast<int>(data[best + 1]), {}};
  const std::size_t count = std::size_t{data[best]} * data[best + 1];
  out.pixels.reserve(count * 4);
  for (std::size_t i = best + 2; i < best + 2 + count; ++i)
    for (const int shift : {16, 8, 0, 24})
      out.pixels.push_back(static_cast<unsigned char>(data[i] >> shift & 0xFF));
  return out;
}

void Tasks::minimize(xcb_window_t w) const {
  constexpr std::uint32_t kIconicState = 3;  // ICCCM 4.1.4
  x_.ask(w, a_.change_state, {kIconicState, 0, 0, 0, 0});
}

void Tasks::close(xcb_window_t w) const {
  constexpr std::uint32_t kFromUser = 2;
  x_.ask(w, a_.close, {0, kFromUser, 0, 0, 0});
}

void Tasks::in_front(xcb_window_t w, bool on) const {
  constexpr std::uint32_t kYes = 1;
  if (on) xcb_change_property(x_.conn(), XCB_PROP_MODE_REPLACE, w, a_.in_front, XCB_ATOM_CARDINAL, 32, 1, &kYes);
  else xcb_delete_property(x_.conn(), w, a_.in_front);
  xcb_flush(x_.conn());
}

void Tasks::fullscreen(xcb_window_t w) const {
  constexpr std::uint32_t kAdd = 1, kFromUser = 2;
  x_.ask(w, a_.state, {kAdd, a_.fullscreen, 0, kFromUser, 0});
}

void Tasks::arrange(Arrangement arrangement, const Area &area) const {
  constexpr std::uint32_t kEverywhere = 0xFFFFFFFF;
  constexpr int kStep = 32, kSmallest = 100;
  const auto current = x_.values(x_.root(), a_.current_workspace, XCB_ATOM_CARDINAL, 1);
  std::vector<xcb_window_t> windows;
  for (const Task &task : tasks_) {
    if (task.skip || task.hidden) continue;
    const auto workspace = x_.values(task.window, a_.workspace, XCB_ATOM_CARDINAL, 1);
    if (workspace.empty() || current.empty() || workspace[0] == current[0] ||
        workspace[0] == kEverywhere)
      windows.push_back(task.window);
  }
  const auto count = static_cast<int>(windows.size());
  for (int i = 0; i < count; ++i) {
    Area r = area;
    switch (arrangement) {
      case Arrangement::Cascade: {
        // Back to the corner before a window would leave the area.
        const int steps = std::max(area.h / 3 / kStep, 1), at = i % steps * kStep;
        r = {area.x + at, area.y + at, area.w * 3 / 5, area.h * 3 / 5};
        break;
      }
      case Arrangement::Stacked:
        r.y += area.h * i / count;
        r.h = area.h * (i + 1) / count - area.h * i / count;
        break;
      case Arrangement::SideBySide:
        r.x += area.w * i / count;
        r.w = area.w * (i + 1) / count - area.w * i / count;
        break;
    }
    const xcb_window_t w = windows[static_cast<std::size_t>(i)];
    constexpr std::uint32_t kRemove = 0, kFromUser = 2, kStatic = XCB_GRAVITY_STATIC;
    constexpr std::uint32_t kAll = 0xFU << 8, kSource = kFromUser << 12;
    x_.ask(w, a_.state, {kRemove, a_.maximized_x, a_.maximized_y, kFromUser, 0});
    auto frame = x_.values(w, a_.extents, XCB_ATOM_CARDINAL, 4);  // left, right, top, bottom
    if (frame.size() != 4) frame = {0, 0, 0, 0};
    const auto inner = [&](int whole, std::size_t a, std::size_t b) {
      return static_cast<std::uint32_t>(
          std::max(whole - static_cast<int>(frame[a] + frame[b]), kSmallest));
    };
    x_.ask(w, a_.move_resize,
           {kStatic | kAll | kSource, static_cast<std::uint32_t>(r.x) + frame[0],
            static_cast<std::uint32_t>(r.y) + frame[2], inner(r.w, 0, 1), inner(r.h, 2, 3)});
    if (arrangement == Arrangement::Cascade) x_.activate(w);  // so that they lie in order
  }
}

std::vector<Tasks::Workspace> Tasks::workspaces() {
  constexpr std::uint32_t kMost = 32;  // as many as anybody can tell apart; others count no further
  const auto number = [this](xcb_atom_t what, std::uint32_t otherwise) {
    const auto values = x_.values(x_.root(), what, XCB_ATOM_CARDINAL, 1);
    return values.empty() ? otherwise : values[0];
  };
  std::vector<Workspace> out(std::clamp(number(a_.workspace_count, 1), 1U, kMost));
  if (const std::uint32_t now = number(a_.current_workspace, 0); now < out.size()) out[now].current = true;
  // One after the other, with a NUL after each.
  const std::string names = x_.text(x_.root(), a_.workspace_names);
  for (std::size_t i = 0, at = 0; i < out.size() && at < names.size(); ++i) {
    const std::size_t end = std::min(names.find('\0', at), names.size());
    out[i].name = names.substr(at, end - at);
    at = end + 1;
  }
  xcb_connection_t *c = x_.conn();
  const Reply<xcb_get_geometry_reply_t> screen{xcb_get_geometry_reply(c, xcb_get_geometry(c, x_.root()), nullptr)};
  if (!screen || screen->width == 0 || screen->height == 0) return out;
  struct Asked {
    const Task *task;
    xcb_get_geometry_cookie_t geometry;
    xcb_translate_coordinates_cookie_t place;
  };
  std::vector<Asked> asked;
  for (const xcb_window_t w : x_.values(x_.root(), a_.stacking, XCB_ATOM_WINDOW, kMaxWindows)) {
    const auto it = std::ranges::find(tasks_, w, &Task::window);
    if (it != tasks_.end() && !it->skip && !it->hidden)
      asked.push_back({&*it, xcb_get_geometry(c, w), xcb_translate_coordinates(c, w, x_.root(), 0, 0)});
  }
  for (const Asked &q : asked) {
    const Reply<xcb_get_geometry_reply_t> size{xcb_get_geometry_reply(c, q.geometry, nullptr)};
    const Reply<xcb_translate_coordinates_reply_t> at{xcb_translate_coordinates_reply(c, q.place, nullptr)};
    const auto on = x_.values(q.task->window, a_.workspace, XCB_ATOM_CARDINAL, 1);
    if (!size || !at) continue;
    const double width = screen->width, height = screen->height;
    for (std::size_t i = 0; i < out.size(); ++i)  // one without a number is on all of them
      if (on.empty() || on[0] == i || on[0] >= out.size())
        out[i].windows.push_back({q.task, at->dst_x / width, at->dst_y / height, size->width / width, size->height / height});
  }
  drain();
  return out;
}

void Tasks::go_to_workspace(std::size_t number) const {
  x_.ask(x_.root(), a_.current_workspace, {static_cast<std::uint32_t>(number), static_cast<std::uint32_t>(n_event_time), 0, 0, 0});
}

void Tasks::toggle_desktop() const {
  const auto now = x_.values(x_.root(), a_.showing, XCB_ATOM_CARDINAL, 1);
  x_.ask(x_.root(), a_.showing, {now.empty() || now[0] == 0 ? 1U : 0U, 0, 0, 0, 0});
}

}  // namespace nde
