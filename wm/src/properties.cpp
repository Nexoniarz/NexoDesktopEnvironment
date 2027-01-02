// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Reading what clients say about themselves, and telling them and the rest of
// the desktop what we did.
#include <algorithm>
#include <array>

#include "i18n.hpp"
#include "wm.hpp"

namespace nexowm {

namespace {

// WM_NORMAL_HINTS flags and field positions (ICCCM 4.1.2.3).
enum : std::uint32_t {
  kMinSize = 1U << 4,
  kMaxSize = 1U << 5,
  kResizeInc = 1U << 6,
  kAspect = 1U << 7,
  kBaseSize = 1U << 8,
  kWinGravity = 1U << 9,
};
constexpr std::size_t kSizeHintsFields = 18;

// WM_HINTS flags (ICCCM 4.1.2.4).
constexpr std::uint32_t kInputHint = 1U << 0;
constexpr std::uint32_t kUrgencyHint = 1U << 8;

// _MOTIF_WM_HINTS: flags, functions, decorations, input mode, status.
constexpr std::uint32_t kMotifDecorations = 1U << 1;

int as_int(std::uint32_t v) { return static_cast<int>(v); }

// Extents and struts from clients, kept in a range that is safe to add up.
int as_length(std::uint32_t v) {
  return static_cast<int>(std::min<std::uint32_t>(v, kMaxCoordinate));
}

}  // namespace

void Wm::read_title(Client &c) {
  c.title = x_.text(c.window, x_.atoms()._NET_WM_NAME);
  if (c.title.empty()) c.title = x_.text(c.window, XCB_ATOM_WM_NAME);
  c.needs_redraw = true;
}

void Wm::read_icon(Client &c) {
  const X11::IconPixels pixels = x_.icon(c.window, style_.icon);
  c.icon = make_icon(pixels.w, pixels.h, pixels.argb, style_.icon);
  c.needs_redraw = true;
}

void Wm::read_protocols(Client &c) {
  constexpr std::uint32_t kMaxProtocols = 64;
  const auto list = x_.cardinals(c.window, x_.atoms().WM_PROTOCOLS, XCB_ATOM_ATOM, kMaxProtocols);
  c.can_delete = std::ranges::find(list, x_.atoms().WM_DELETE_WINDOW) != list.end();
  c.takes_focus = std::ranges::find(list, x_.atoms().WM_TAKE_FOCUS) != list.end();
  c.answers_ping = std::ranges::find(list, x_.atoms()._NET_WM_PING) != list.end();
  c.announces_drawing = std::ranges::find(list, x_.atoms()._NET_WM_SYNC_REQUEST) != list.end();
  read_sync_counter(c);
}

void Wm::read_size_hints(Client &c) {
  auto h = x_.cardinals(c.window, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS,
                        kSizeHintsFields);
  h.resize(kSizeHintsFields, 0);  // old clients store fewer fields
  const std::uint32_t flags = h[0];
  SizeLimits l;
  if (flags & kMinSize) l.min = {as_int(h[5]), as_int(h[6])};
  if (flags & kMaxSize) l.max = {as_int(h[7]), as_int(h[8])};
  if (flags & kResizeInc) l.increment = {as_int(h[9]), as_int(h[10])};
  if (flags & kAspect) {
    l.min_aspect = {as_int(h[11]), as_int(h[12])};
    l.max_aspect = {as_int(h[13]), as_int(h[14])};
  }
  // Each of the two stands in for the other when only one is given.
  if (flags & kBaseSize) l.base = {as_int(h[15]), as_int(h[16])};
  else if (flags & kMinSize) l.base = l.min;
  if (!(flags & kMinSize) && (flags & kBaseSize)) l.min = l.base;
  c.limits = sanitize(l);
  c.gravity = (flags & kWinGravity) ? as_int(h[17]) : 1;
}

void Wm::read_wm_hints(Client &c) {
  constexpr std::uint32_t kFields = 9;
  const auto h = x_.cardinals(c.window, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, kFields);
  c.accepts_input = h.size() < 2 || !(h[0] & kInputHint) || h[1] != 0;
  const bool urgent = !h.empty() && (h[0] & kUrgencyHint) && active_ != &c;
  if (urgent && !c.urgent) {
    c.urgent = true;
    c.needs_redraw = true;
  }
}

void Wm::read_transient(Client &c) {
  const auto v = x_.cardinals(c.window, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
  c.transient_for = XCB_WINDOW_NONE;
  if (!v.empty() && v[0] != c.window) c.transient_for = v[0];
  stack_dirty_ = true;
}

void Wm::read_type(Client &c) {
  const Atoms &a = x_.atoms();
  constexpr std::uint32_t kMaxTypes = 16;
  c.type = c.transient_for != XCB_WINDOW_NONE ? WindowType::Dialog : WindowType::Normal;
  // The first type we know counts.
  for (const xcb_atom_t t :
       x_.cardinals(c.window, a._NET_WM_WINDOW_TYPE, XCB_ATOM_ATOM, kMaxTypes)) {
    if (t == a._NET_WM_WINDOW_TYPE_NORMAL) c.type = WindowType::Normal;
    else if (t == a._NET_WM_WINDOW_TYPE_DIALOG) c.type = WindowType::Dialog;
    else if (t == a._NET_WM_WINDOW_TYPE_UTILITY || t == a._NET_WM_WINDOW_TYPE_TOOLBAR ||
             t == a._NET_WM_WINDOW_TYPE_MENU)
      c.type = WindowType::Utility;
    else if (t == a._NET_WM_WINDOW_TYPE_SPLASH) c.type = WindowType::Splash;
    else if (t == a._NET_WM_WINDOW_TYPE_DOCK) c.type = WindowType::Dock;
    else if (t == a._NET_WM_WINDOW_TYPE_DESKTOP) c.type = WindowType::Desktop;
    else if (t == a._NET_WM_WINDOW_TYPE_NOTIFICATION) c.type = WindowType::Notification;
    else continue;
    break;
  }
}

void Wm::read_motif_hints(Client &c) {
  constexpr std::uint32_t kFields = 5;
  const xcb_atom_t atom = x_.atoms()._MOTIF_WM_HINTS;
  const auto h = x_.cardinals(c.window, atom, atom, kFields);
  const bool undecorated = h.size() >= 3 && (h[0] & kMotifDecorations) && h[2] == 0;
  c.wants_decoration = !undecorated && !c.is_furniture() && c.type != WindowType::Splash &&
                       c.type != WindowType::Notification;
}

void Wm::read_csd(Client &c) {
  const auto v = x_.cardinals(c.window, x_.atoms()._GTK_FRAME_EXTENTS, XCB_ATOM_CARDINAL, 4);
  c.csd = v.size() == 4
              ? Extents{as_length(v[0]), as_length(v[1]), as_length(v[2]), as_length(v[3])}
              : Extents{};
}

void Wm::read_look(Client &c) {
  c.own_look = x_.cardinals(c.window, x_.atoms()._NEXO_LOOK, XCB_ATOM_CARDINAL, 2);
}

void Wm::pass_opacity(const Client &c) {
  const xcb_atom_t name = x_.atoms()._NET_WM_WINDOW_OPACITY;
  const auto opacity = x_.cardinals(c.window, name, XCB_ATOM_CARDINAL, 1);
  if (opacity.empty()) xcb_delete_property(x_, c.frame, name);
  else x_.set_cardinals(c.frame, name, XCB_ATOM_CARDINAL, opacity);
}

void Wm::read_strut(Client &c) {
  constexpr std::uint32_t kPartialFields = 12, kSimpleFields = 4;
  const Atoms &a = x_.atoms();
  const std::optional<Strut> old = c.strut;
  c.strut.reset();
  auto v = x_.cardinals(c.window, a._NET_WM_STRUT_PARTIAL, XCB_ATOM_CARDINAL, kPartialFields);
  if (v.size() < kPartialFields) {
    v = x_.cardinals(c.window, a._NET_WM_STRUT, XCB_ATOM_CARDINAL, kSimpleFields);
  }
  if (v.size() >= kSimpleFields) {
    Strut s;
    s.left = as_length(v[0]);
    s.right = as_length(v[1]);
    s.top = as_length(v[2]);
    s.bottom = as_length(v[3]);
    if (v.size() >= kPartialFields) {
      s.left_start = as_length(v[4]);
      s.left_end = as_length(v[5]);
      s.right_start = as_length(v[6]);
      s.right_end = as_length(v[7]);
      s.top_start = as_length(v[8]);
      s.top_end = as_length(v[9]);
      s.bottom_start = as_length(v[10]);
      s.bottom_end = as_length(v[11]);
    }
    if (s.left || s.right || s.top || s.bottom) c.strut = s;
  }
  if (c.strut != old) workareas_dirty_ = true;
}

void Wm::read_initial_state(Client &c) {
  const Atoms &a = x_.atoms();
  constexpr std::uint32_t kMaxStates = 32;
  for (const xcb_atom_t s : x_.cardinals(c.window, a._NET_WM_STATE, XCB_ATOM_ATOM, kMaxStates)) {
    if (s == a._NET_WM_STATE_MODAL) c.modal = true;
    else if (s == a._NET_WM_STATE_STICKY) c.workspace = kAllWorkspaces;
    else if (s == a._NET_WM_STATE_MAXIMIZED_HORZ) c.max_horz = true;
    else if (s == a._NET_WM_STATE_MAXIMIZED_VERT) c.max_vert = true;
    else if (s == a._NET_WM_STATE_FULLSCREEN) c.fullscreen = true;
    else if (s == a._NET_WM_STATE_ABOVE) c.above = true;
    else if (s == a._NET_WM_STATE_BELOW) c.below = true;
    else if (s == a._NET_WM_STATE_SKIP_TASKBAR) c.skip_taskbar = true;
    else if (s == a._NET_WM_STATE_SKIP_PAGER) c.skip_pager = true;
    else if (s == a._NET_WM_STATE_HIDDEN) c.minimized = true;
    else if (s == a._NET_WM_STATE_DEMANDS_ATTENTION) c.urgent = true;
  }
  constexpr std::uint32_t kStateHint = 1U << 1;
  const auto hints = x_.cardinals(c.window, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 9);
  if (hints.size() >= 3 && (hints[0] & kStateHint) && hints[2] == kIconicState &&
      x_.cardinals(c.window, a.WM_STATE, a.WM_STATE, 2).empty())
    c.minimized = true;

  if (c.is_furniture()) {
    c.workspace = kAllWorkspaces;
    c.minimized = false;
    return;
  }
  const auto desktop = x_.cardinals(c.window, a._NET_WM_DESKTOP, XCB_ATOM_CARDINAL, 1);
  if (!desktop.empty())
    c.workspace = desktop[0] == kAllWorkspaces ? desktop[0]
                                               : std::min(desktop[0], workspace_count_ - 1);
  else if (const Client *parent = find(c.transient_for))
    c.workspace = parent->workspace;
}

std::optional<std::uint32_t> Wm::user_time(const Client &c) const {
  const Atoms &a = x_.atoms();
  const auto other = x_.cardinals(c.window, a._NET_WM_USER_TIME_WINDOW, XCB_ATOM_WINDOW, 1);
  auto v = x_.cardinals(other.empty() ? c.window : other[0], a._NET_WM_USER_TIME,
                        XCB_ATOM_CARDINAL, 1);
  if (v.empty()) return std::nullopt;
  return v[0];
}

Extents Wm::extents_for(const Client &c) const {
  if (!c.decorated()) return {};
  const int side = c.max_horz ? 0 : style_.border;
  const int bottom = c.max_vert ? 0 : style_.border;
  return {side, side, style_.title_height, bottom};
}

void Wm::write_state(const Client &c) {
  const Atoms &a = x_.atoms();
  std::vector<std::uint32_t> states;
  const auto add = [&](bool on, xcb_atom_t atom) {
    if (on) states.push_back(atom);
  };
  add(c.modal, a._NET_WM_STATE_MODAL);
  add(c.workspace == kAllWorkspaces, a._NET_WM_STATE_STICKY);
  add(c.max_horz, a._NET_WM_STATE_MAXIMIZED_HORZ);
  add(c.max_vert, a._NET_WM_STATE_MAXIMIZED_VERT);
  add(c.fullscreen, a._NET_WM_STATE_FULLSCREEN);
  add(c.above, a._NET_WM_STATE_ABOVE);
  add(c.below, a._NET_WM_STATE_BELOW);
  add(c.skip_taskbar, a._NET_WM_STATE_SKIP_TASKBAR);
  add(c.skip_pager, a._NET_WM_STATE_SKIP_PAGER);
  add(c.minimized, a._NET_WM_STATE_HIDDEN);
  add(c.urgent, a._NET_WM_STATE_DEMANDS_ATTENTION);
  add(active_ == &c, a._NET_WM_STATE_FOCUSED);
  x_.set_cardinals(c.window, a._NET_WM_STATE, XCB_ATOM_ATOM, states);

  std::vector<std::uint32_t> actions{a._NET_WM_ACTION_CLOSE};
  if (!c.is_furniture()) {
    actions.insert(actions.end(), {a._NET_WM_ACTION_MOVE, a._NET_WM_ACTION_MINIMIZE,
                                   a._NET_WM_ACTION_CHANGE_DESKTOP, a._NET_WM_ACTION_FULLSCREEN});
    if (c.resizable())
      actions.insert(actions.end(), {a._NET_WM_ACTION_RESIZE, a._NET_WM_ACTION_MAXIMIZE_HORZ,
                                     a._NET_WM_ACTION_MAXIMIZE_VERT});
  }
  x_.set_cardinals(c.window, a._NET_WM_ALLOWED_ACTIONS, XCB_ATOM_ATOM, actions);
}

void Wm::write_workspace(const Client &c) {
  x_.set_cardinals(c.window, x_.atoms()._NET_WM_DESKTOP, XCB_ATOM_CARDINAL, {c.workspace});
}

void Wm::write_wm_state(const Client &c, std::uint32_t state) {
  x_.set_cardinals(c.window, x_.atoms().WM_STATE, x_.atoms().WM_STATE, 
                   {state, std::uint32_t{XCB_WINDOW_NONE}});
}

void Wm::write_extents(const Client &c) {
  const Extents &e = c.extents;
  x_.set_cardinals(c.window, x_.atoms()._NET_FRAME_EXTENTS, XCB_ATOM_CARDINAL,
                   {static_cast<std::uint32_t>(e.left), static_cast<std::uint32_t>(e.right),
                    static_cast<std::uint32_t>(e.top), static_cast<std::uint32_t>(e.bottom)});
}

void Wm::write_client_lists() {
  std::vector<std::uint32_t> list;
  for (const auto &c : clients_) list.push_back(c->window);
  x_.set_cardinals(x_.root(), x_.atoms()._NET_CLIENT_LIST, XCB_ATOM_WINDOW, list);
}

void Wm::write_workspaces() {
  const Atoms &a = x_.atoms();
  const xcb_window_t root = x_.root();
  x_.set_cardinals(root, a._NET_NUMBER_OF_DESKTOPS, XCB_ATOM_CARDINAL, {workspace_count_});
  x_.set_cardinals(root, a._NET_CURRENT_DESKTOP, XCB_ATOM_CARDINAL, {workspace_});
  std::string names;
  for (std::uint32_t i = 1; i <= workspace_count_; ++i) {
    std::array<char, 128> name{};
    // TRANSLATORS: the name of a workspace (virtual desktop), such as "Workspace 2"
    std::snprintf(name.data(), name.size(), _("Workspace %u"), static_cast<unsigned>(i));
    names += name.data();
    names += '\0';  // the names are NUL-separated, NUL-terminated
  }
  x_.set_utf8(root, a._NET_DESKTOP_NAMES, names);
}

void Wm::send_protocol(const Client &c, xcb_atom_t protocol, xcb_timestamp_t time, std::uint32_t third,
                       std::uint32_t fourth) {
  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = c.window;
  message.type = x_.atoms().WM_PROTOCOLS;
  message.data.data32[0] = protocol;
  message.data.data32[1] = time;
  message.data.data32[2] = third;
  message.data.data32[3] = fourth;
  xcb_send_event(x_, 0, c.window, XCB_EVENT_MASK_NO_EVENT,
                 reinterpret_cast<const char *>(&message));
}

}  // namespace nexowm
