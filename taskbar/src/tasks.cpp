// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
#include "tasks.hpp"

#include <NTK/Ntk.H>

#include <algorithm>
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

Tasks::Tasks(std::function<void()> changed, std::function<void()> lost)
    : changed_(std::move(changed)), lost_(std::move(lost)) {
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
        .notification = x_.atom("_NET_WM_WINDOW_TYPE_NOTIFICATION")};
  const std::uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
  xcb_change_window_attributes(x_.conn(), x_.root(), XCB_CW_EVENT_MASK, &mask);
  Ntk::add_fd(xcb_get_file_descriptor(x_.conn()), NTK_READ, on_readable, this);
  read_list();
  drain();
}

Tasks::~Tasks() {
  Ntk::remove_timeout(on_changed, this);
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
  while (const Reply<xcb_generic_event_t> event{xcb_poll_for_event(x_.conn())})
    if ((event->response_type & 0x7F) == XCB_PROPERTY_NOTIFY)
      handle(*reinterpret_cast<const xcb_property_notify_event_t *>(event.get()));
}

void Tasks::handle(const xcb_property_notify_event_t &event) {
  if (event.window == x_.root()) {
    if (event.atom == a_.client_list || event.atom == a_.active) read_list();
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
    const std::uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(x_.conn(), w, XCB_CW_EVENT_MASK, &mask);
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

void Tasks::toggle_desktop() const {
  const auto now = x_.values(x_.root(), a_.showing, XCB_ATOM_CARDINAL, 1);
  x_.ask(x_.root(), a_.showing, {now.empty() || now[0] == 0 ? 1U : 0U, 0, 0, 0, 0});
}

}  // namespace nde
