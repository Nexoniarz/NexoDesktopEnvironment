// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// What the user, or a program on their behalf, can do with windows.
#include <algorithm>
#include <charconv>

#include "log.hpp"
#include "wm.hpp"

namespace nexowm {

void Wm::focus(Client *c) {
  Client *previous = active_;
  if (c && !c->accepts_input && !c->takes_focus) return;  // it wants no keyboard
  active_ = c;
  const xcb_timestamp_t now = server_time();
  if (!c) {
    focus_sequence_ =
        xcb_set_input_focus(x_, XCB_INPUT_FOCUS_POINTER_ROOT, support_, now).sequence;
  } else {
    if (c->accepts_input)
      focus_sequence_ =
          xcb_set_input_focus(x_, XCB_INPUT_FOCUS_POINTER_ROOT, c->window, now).sequence;
    if (c->takes_focus) send_protocol(*c, x_.atoms().WM_TAKE_FOCUS, now);
    std::erase(recent_, c);
    recent_.insert(recent_.begin(), c);
    c->urgent = false;
  }
  x_.set_cardinals(x_.root(), x_.atoms()._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW,
                   {c ? c->window : static_cast<xcb_window_t>(XCB_WINDOW_NONE)});
  for (Client *changed : {previous, c}) {
    if (!changed) continue;
    changed->needs_redraw = true;
    write_state(*changed);
  }
  stack_dirty_ = true;  // fullscreen windows are only on top while in use
}

void Wm::focus_best() {
  for (Client *c : recent_)
    if (c->mapped && !c->is_furniture() && (c->accepts_input || c->takes_focus)) {
      focus(c);
      return;
    }
  focus(nullptr);
}

void Wm::activate(Client &c) {
  showing_desktop_ = false;
  x_.set_cardinals(x_.root(), x_.atoms()._NET_SHOWING_DESKTOP, XCB_ATOM_CARDINAL, {0});
  if (Client *parent = find(c.transient_for); parent && parent->minimized)
    set_minimized(*parent, false);
  if (c.minimized) {
    c.minimized = false;
    write_state(c);
  }
  if (c.workspace != kAllWorkspaces && c.workspace != workspace_) switch_workspace(c.workspace);
  update_all_visibility();
  raise(c);
  // A modal dialog gets what is meant for its window.
  Client *target = &c;
  for (Client *other : recent_)
    if (other->modal && other->mapped && find(other->transient_for) == &c) target = other;
  focus(target);
}

void Wm::close(Client &c) {
  if (!c.can_delete || c.hangs) {
    xcb_kill_client(x_, c.window);
    return;
  }
  send_protocol(c, x_.atoms().WM_DELETE_WINDOW, server_time());
  ask_for_life(c);
}

void Wm::set_minimized(Client &c, bool on) {
  if (c.minimized == on || c.is_furniture()) return;
  c.minimized = on;
  write_state(c);
  update_all_visibility();
  if (active_ && !active_->mapped) focus_best();
}

void Wm::set_maximized(Client &c, bool horz, bool vert) {
  if (c.is_furniture() || ((horz || vert) && !c.resizable())) return;
  c.max_horz = horz;
  c.max_vert = vert;
  c.tile = Tile::None;
  layout(c);
  write_state(c);
}

void Wm::set_fullscreen(Client &c, bool on) {
  if (c.is_furniture()) return;
  c.fullscreen = on;
  layout(c);
  write_state(c);
  stack_dirty_ = true;
}

void Wm::set_tile(Client &c, Tile tile) {
  if (c.is_furniture() || c.fullscreen || !c.resizable()) return;
  c.max_horz = c.max_vert = false;
  c.tile = tile;
  layout(c);
  write_state(c);
}

void Wm::move_to_workspace(Client &c, std::uint32_t workspace) {
  if (c.is_furniture()) return;
  const std::uint32_t target =
      workspace == kAllWorkspaces ? workspace : std::min(workspace, workspace_count_ - 1);
  // Dialogs go with their window.
  for (Client *w : stack_) {
    if (w != &c && find(w->transient_for) != &c) continue;
    w->workspace = target;
    write_workspace(*w);
    write_state(*w);
  }
  update_all_visibility();
  if (active_ && !active_->mapped) focus_best();
}

void Wm::switch_workspace(std::uint32_t workspace) {
  if (workspace >= workspace_count_ || workspace == workspace_) return;
  workspace_ = workspace;
  x_.set_cardinals(x_.root(), x_.atoms()._NET_CURRENT_DESKTOP, XCB_ATOM_CARDINAL, {workspace_});
  update_all_visibility();
  if (!active_ || !active_->mapped) focus_best();
}

void Wm::set_workspace_count(std::uint32_t count) {
  constexpr std::uint32_t kMost = 32;
  workspace_count_ = std::clamp<std::uint32_t>(count, 1, kMost);
  workspace_ = std::min(workspace_, workspace_count_ - 1);
  for (const auto &c : clients_)
    if (c->workspace != kAllWorkspaces && c->workspace >= workspace_count_) {
      c->workspace = workspace_count_ - 1;
      write_workspace(*c);
    }
  write_workspaces();
  refresh_workareas();
  update_all_visibility();
  if (active_ && !active_->mapped) focus_best();
}

void Wm::set_showing_desktop(bool on) {
  if (showing_desktop_ == on) return;
  showing_desktop_ = on;
  x_.set_cardinals(x_.root(), x_.atoms()._NET_SHOWING_DESKTOP, XCB_ATOM_CARDINAL,
                   {on ? 1U : 0U});
  update_all_visibility();
  focus_best();
}

// The program that owns this selection gets a message of the same name.
void Wm::tell_owner(xcb_window_t owner, xcb_atom_t selection, std::uint32_t what, std::uint32_t time) {
  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = owner;
  message.type = selection;
  message.data.data32[0] = what;
  message.data.data32[1] = time;
  xcb_send_event(x_, 0, owner, 0, reinterpret_cast<const char *>(&message));
}

xcb_window_t Wm::owner_of(xcb_atom_t selection) {
  const Reply<xcb_get_selection_owner_reply_t> reply(
      xcb_get_selection_owner_reply(x_, xcb_get_selection_owner(x_, selection), nullptr));
  return reply ? reply->owner : xcb_window_t{XCB_WINDOW_NONE};
}

// The desktop's start screen owns this selection while it runs.
void Wm::tell_taskbar(std::uint32_t what) {
  const xcb_atom_t start = x_.atoms()._NEXO_START;
  const xcb_window_t owner = owner_of(start);
  if (owner == XCB_WINDOW_NONE) return;
  // It wants the keyboard, which is ours as long as the shortcut is held.
  xcb_ungrab_keyboard(x_, XCB_CURRENT_TIME);
  tell_owner(owner, start, what, server_time());  // a grab with an older time is refused
}

// As the buttons in our programs, see send_cue.hpp in the common folder.
void Wm::click() {
  constexpr std::uint32_t kClick = 0;
  const xcb_atom_t sound = x_.atoms()._NEXO_SOUND;
  if (const xcb_window_t owner = owner_of(sound); owner != XCB_WINDOW_NONE) tell_owner(owner, sound, kClick, 0);
}

void Wm::run_action(const std::string &action) {
  constexpr std::string_view kExec = "exec:", kGo = "workspace-", kMove = "move-to-workspace-";
  if (action.starts_with(kExec)) {
    spawn(action.substr(kExec.size()));
    return;
  }
  if (action == "terminal") {
    if (!spawn("nexo-terminal")) spawn("xterm");
    return;
  }

  const auto number_after = [&](std::string_view prefix) -> std::optional<std::uint32_t> {
    std::uint32_t n = 0;
    const char *begin = action.data() + prefix.size(), *end = action.data() + action.size();
    const auto [stop, error] = std::from_chars(begin, end, n);
    if (error != std::errc{} || stop != end || n == 0) return std::nullopt;
    return n - 1;
  };
  if (action.starts_with(kMove) && !action.ends_with("-next") && !action.ends_with("-previous")) {
    const auto n = number_after(kMove);
    if (n && active_ && *n < workspace_count_) move_to_workspace(*active_, *n);
    return;
  }
  if (action == "workspace-next") return switch_workspace((workspace_ + 1) % workspace_count_);
  if (action == "workspace-previous")
    return switch_workspace((workspace_ + workspace_count_ - 1) % workspace_count_);
  if (action.starts_with(kGo)) {
    if (const auto n = number_after(kGo)) switch_workspace(*n);
    return;
  }
  if (action == "show-desktop") return set_showing_desktop(!showing_desktop_);
  if (action == "start") return tell_taskbar(kOpenStart);
  if (action == "quick-settings") return tell_taskbar(kOpenQuickSettings);
  if (action == "reload") return reload();
  if (action == "quit") {
    running_ = false;
    return;
  }

  if (!active_ || active_->is_furniture()) return;
  run_window_action(*active_, action);
}

void Wm::run_window_action(Client &c, const std::string &action) {
  // The same key again undoes it.
  const auto toggle_tile = [&](Tile t) { set_tile(c, c.tile == t ? Tile::None : t); };
  if (action == "close") close(c);
  else if (action == "kill") xcb_kill_client(x_, c.window);
  else if (action == "minimize") set_minimized(c, true);
  else if (action == "maximize") set_maximized(c, !c.maximized(), !c.maximized());
  else if (action == "fullscreen") set_fullscreen(c, !c.fullscreen);
  else if (action == "tile-left") toggle_tile(Tile::Left);
  else if (action == "tile-right") toggle_tile(Tile::Right);
  else if (action == "tile-up" || action == "tile-down") {
    // From a half to its quarter, and from the opposite quarter back.
    const bool up = action == "tile-up";
    switch (c.tile) {
      case Tile::Left: set_tile(c, up ? Tile::TopLeft : Tile::BottomLeft); break;
      case Tile::Right: set_tile(c, up ? Tile::TopRight : Tile::BottomRight); break;
      case Tile::TopLeft: if (!up) set_tile(c, Tile::Left); break;
      case Tile::TopRight: if (!up) set_tile(c, Tile::Right); break;
      case Tile::BottomLeft: if (up) set_tile(c, Tile::Left); break;
      case Tile::BottomRight: if (up) set_tile(c, Tile::Right); break;
      case Tile::None: break;
    }
  } else if (action == "above") {
    c.above = !c.above;
    c.below = false;
    write_state(c);
    stack_dirty_ = true;
  } else if (action == "sticky") {
    move_to_workspace(c, c.workspace == kAllWorkspaces ? workspace_ : kAllWorkspaces);
  } else if (action == "move-to-workspace-next" || action == "move-to-workspace-previous") {
    if (c.workspace == kAllWorkspaces) return;
    const std::uint32_t step = action.ends_with("-next") ? 1 : workspace_count_ - 1;
    move_to_workspace(c, (c.workspace + step) % workspace_count_);
  } else if (action == "menu") open_menu_by_key(c);
  else if (action == "move") begin_key_drag(c, false);
  else if (action == "resize") begin_key_drag(c, true);
  else if (action == "raise") raise(c);
  else if (action == "lower") lower(c);
}

}  // namespace nexowm
