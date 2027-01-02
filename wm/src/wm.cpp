// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// Starting and stopping, and taking windows into management.
#include "wm.hpp"

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/randr.h>
#include <xcb/shape.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <stdexcept>

#include "alive.hpp"
#include "log.hpp"

extern char **environ;

namespace nexowm {

namespace {

constexpr std::uint32_t kRootEvents =
    XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
    XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE |
    XCB_EVENT_MASK_FOCUS_CHANGE;

constexpr std::uint32_t kClientEvents =
    XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_FOCUS_CHANGE;

constexpr std::uint32_t kHandleEvents = XCB_EVENT_MASK_BUTTON_PRESS |
                                        XCB_EVENT_MASK_BUTTON_RELEASE |
                                        XCB_EVENT_MASK_POINTER_MOTION;

constexpr std::uint8_t kArgbDepth = 32;
constexpr double kBaseDpi = 96.0;
constexpr int kReplaceTimeoutSeconds = 10;

// ICCCM 4.1.2.3: the window gravity decides which point of the frame stays
// where the client asked to be. 0, 1 and 2 mean start, middle and end.
constexpr int kGravityStatic = 10;

std::optional<int> gravity_column(int gravity) {
  if (gravity < 1 || gravity > 9) return std::nullopt;
  return (gravity - 1) % 3;
}
std::optional<int> gravity_row(int gravity) {
  if (gravity < 1 || gravity > 9) return std::nullopt;
  return (gravity - 1) / 3;
}

}  // namespace

Rect apply_gravity(Rect r, int gravity, const Extents &e, int sign) {
  if (gravity == kGravityStatic) return r;
  const int column = gravity_column(gravity).value_or(0);
  const int row = gravity_row(gravity).value_or(0);
  r.x += sign * (e.left - column * (e.left + e.right) / 2);
  r.y += sign * (e.top - row * (e.top + e.bottom) / 2);
  return r;
}

Wm::Wm(X11 &x, std::string config_path, bool replace)
    : x_(x), config_path_(std::move(config_path)), keys_(x) {
  has_shape_ = x_.has_extension(&xcb_shape_id);
  if (has_shape_) shape_event_ = xcb_get_extension_data(x_, &xcb_shape_id)->first_event;
  has_randr_ = x_.has_extension(&xcb_randr_id);
  if (has_randr_) randr_event_ = xcb_get_extension_data(x_, &xcb_randr_id)->first_event;

  // An input-only window off the screen: owns the selection, proves to
  // programs that a window manager runs, and takes the focus when no window
  // has it, so that key combinations always work.
  support_ = xcb_generate_id(x_);
  const std::uint32_t values[] = {1, XCB_EVENT_MASK_PROPERTY_CHANGE};
  xcb_create_window(x_, 0, support_, x_.root(), -100, -100, 1, 1, 0,
                    XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT,
                    XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
  xcb_map_window(x_, support_);

  acquire_selection(replace);
  redirect_root();

  watch_compositor();
  reload();
  announce();
  watch_super();
  watch_sync();
  load_cursors();
  manage_existing();
  focus_best();
  if (config_.xorg_warning && x_.server_kind() == ServerKind::XOrg) show_server_notice();
}

Wm::~Wm() {
  if (!xcb_connection_has_error(x_)) {
    if (switch_) end_switch(false);
    close_menu();
    end_drag();
    close_notice();
    // Bottom to top, so the windows keep their order for the next manager.
    const std::vector<Client *> order = stack_;
    for (Client *c : order) unmanage(*c, false, false);
    for (const auto &[edges, cursor] : cursors_) xcb_free_cursor(x_, cursor);
    xcb_delete_property(x_, x_.root(), x_.atoms()._NET_SUPPORTING_WM_CHECK);
    xcb_set_input_focus(x_, XCB_INPUT_FOCUS_POINTER_ROOT, XCB_INPUT_FOCUS_POINTER_ROOT,
                        XCB_CURRENT_TIME);
    // Only one client can redirect the root window. Let go of it before the
    // selection's window goes: that is what the next manager waits for.
    const std::uint32_t no_events = XCB_EVENT_MASK_NO_EVENT;
    xcb_change_window_attributes(x_, x_.root(), XCB_CW_EVENT_MASK, &no_events);
    xcb_destroy_window(x_, support_);
    // Wait until the server has done all this. Disconnecting with unread
    // events resets the connection, and requests on their way would be lost.
    const Reply<xcb_get_input_focus_reply_t> done(
        xcb_get_input_focus_reply(x_, xcb_get_input_focus(x_), nullptr));
  }
  if (cursor_context_) xcb_cursor_context_free(cursor_context_);
}

void Wm::acquire_selection(bool replace) {
  selection_ = x_.intern("WM_S" + std::to_string(x_.screen_number()));
  lock_ = x_.intern("_NEXO_LOCK_S" + std::to_string(x_.screen_number()));
  const auto owner = [&]() -> xcb_window_t {
    const Reply<xcb_get_selection_owner_reply_t> reply(
        xcb_get_selection_owner_reply(x_, xcb_get_selection_owner(x_, selection_), nullptr));
    return reply ? reply->owner : static_cast<xcb_window_t>(XCB_WINDOW_NONE);
  };

  const xcb_window_t previous = owner();
  if (previous != XCB_WINDOW_NONE) {
    if (!replace)
      throw std::runtime_error("another window manager is running (use --replace)");
    const std::uint32_t mask = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_change_window_attributes(x_, previous, XCB_CW_EVENT_MASK, &mask);
  }
  const xcb_timestamp_t now = server_time();
  xcb_set_selection_owner(x_, support_, selection_, now);
  if (owner() != support_) throw std::runtime_error("cannot become the window manager");

  // The old manager destroys its window when it is done (ICCCM 2.8).
  if (previous != XCB_WINDOW_NONE) {
    const auto deadline = Clock::now() + std::chrono::seconds(kReplaceTimeoutSeconds);
    while (true) {
      const Reply<xcb_get_window_attributes_reply_t> alive(xcb_get_window_attributes_reply(
          x_, xcb_get_window_attributes(x_, previous), nullptr));
      if (!alive) break;
      const auto left =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
      if (left.count() <= 0 || xcb_connection_has_error(x_))
        throw std::runtime_error("the other window manager does not leave");
      // Its DestroyNotify wakes us; poll again now and then in case the
      // event was read already.
      constexpr int kPollMilliseconds = 50;
      pollfd fd{xcb_get_file_descriptor(x_), POLLIN, 0};
      poll(&fd, 1, std::min<int>(kPollMilliseconds, static_cast<int>(left.count())));
      while (xcb_generic_event_t *e = xcb_poll_for_event(x_)) pending_.emplace_back(e);
    }
  }

  xcb_client_message_event_t message{};
  message.response_type = XCB_CLIENT_MESSAGE;
  message.format = 32;
  message.window = x_.root();
  message.type = x_.atoms().MANAGER;
  message.data.data32[0] = now;
  message.data.data32[1] = selection_;
  message.data.data32[2] = support_;
  xcb_send_event(x_, 0, x_.root(), XCB_EVENT_MASK_STRUCTURE_NOTIFY,
                 reinterpret_cast<const char *>(&message));
}

void Wm::redirect_root() {
  const Reply<xcb_generic_error_t> error(xcb_request_check(
      x_, xcb_change_window_attributes_checked(x_, x_.root(), XCB_CW_EVENT_MASK, &kRootEvents)));
  if (error)
    throw std::runtime_error(
        "another window manager, one that cannot be replaced, is running");
  if (has_randr_)
    xcb_randr_select_input(x_, x_.root(),
                           XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE |
                               XCB_RANDR_NOTIFY_MASK_CRTC_CHANGE |
                               XCB_RANDR_NOTIFY_MASK_OUTPUT_CHANGE);
}

void Wm::announce() {
  const Atoms &a = x_.atoms();
  const xcb_window_t root = x_.root();
  x_.set_cardinals(root, a._NET_SUPPORTING_WM_CHECK, XCB_ATOM_WINDOW, {support_});
  x_.set_cardinals(support_, a._NET_SUPPORTING_WM_CHECK, XCB_ATOM_WINDOW, {support_});
  x_.set_utf8(support_, a._NET_WM_NAME, "NexoWM");
  x_.set_cardinals(
      root, a._NET_SUPPORTED, XCB_ATOM_ATOM,
      {a._NET_SUPPORTED, a._NET_SUPPORTING_WM_CHECK, a._NET_CLIENT_LIST,
       a._NET_CLIENT_LIST_STACKING, a._NET_NUMBER_OF_DESKTOPS, a._NET_DESKTOP_GEOMETRY,
       a._NET_DESKTOP_VIEWPORT, a._NET_CURRENT_DESKTOP, a._NET_DESKTOP_NAMES,
       a._NET_ACTIVE_WINDOW, a._NET_WORKAREA, a._NET_SHOWING_DESKTOP, a._NET_CLOSE_WINDOW,
       a._NET_MOVERESIZE_WINDOW, a._NET_WM_MOVERESIZE, a._NET_REQUEST_FRAME_EXTENTS,
       a._NET_FRAME_EXTENTS, a._GTK_FRAME_EXTENTS, a._GTK_SHOW_WINDOW_MENU, a._NET_WM_NAME, a._NET_WM_DESKTOP,
       a._NET_WM_PING, a._NET_WM_SYNC_REQUEST,
       a._NET_WM_USER_TIME, a._NET_WM_USER_TIME_WINDOW, a._NET_WM_STRUT,
       a._NET_WM_STRUT_PARTIAL, a._NET_WM_ALLOWED_ACTIONS, a._NET_WM_ACTION_MOVE,
       a._NET_WM_ACTION_RESIZE, a._NET_WM_ACTION_MINIMIZE, a._NET_WM_ACTION_MAXIMIZE_HORZ,
       a._NET_WM_ACTION_MAXIMIZE_VERT, a._NET_WM_ACTION_FULLSCREEN,
       a._NET_WM_ACTION_CHANGE_DESKTOP, a._NET_WM_ACTION_CLOSE, a._NET_WM_STATE,
       a._NET_WM_STATE_MODAL, a._NET_WM_STATE_STICKY, a._NET_WM_STATE_MAXIMIZED_VERT,
       a._NET_WM_STATE_MAXIMIZED_HORZ, a._NET_WM_STATE_SKIP_TASKBAR,
       a._NET_WM_STATE_SKIP_PAGER, a._NET_WM_STATE_HIDDEN, a._NET_WM_STATE_FULLSCREEN,
       a._NET_WM_STATE_ABOVE, a._NET_WM_STATE_BELOW, a._NET_WM_STATE_DEMANDS_ATTENTION,
       a._NET_WM_STATE_FOCUSED, a._NET_WM_WINDOW_TYPE, a._NET_WM_WINDOW_TYPE_DESKTOP,
       a._NET_WM_WINDOW_TYPE_DOCK, a._NET_WM_WINDOW_TYPE_TOOLBAR, a._NET_WM_WINDOW_TYPE_MENU,
       a._NET_WM_WINDOW_TYPE_UTILITY, a._NET_WM_WINDOW_TYPE_SPLASH,
       a._NET_WM_WINDOW_TYPE_DIALOG, a._NET_WM_WINDOW_TYPE_NOTIFICATION,
       a._NET_WM_WINDOW_TYPE_NORMAL});
  x_.set_cardinals(root, a._NET_SHOWING_DESKTOP, XCB_ATOM_CARDINAL, {0});

  // For the rest of NDE (settings, login manager): which server this is, and
  // whether NDE recommends it.
  const ServerKind kind = x_.server_kind();
  const char *name = kind == ServerKind::XPrism   ? "xprism recommended"
                     : kind == ServerKind::XLibre ? "xlibre recommended"
                     : kind == ServerKind::XOrg   ? "xorg discouraged"
                                                  : "other unknown";
  x_.set_utf8(root, a._NEXOWM_SERVER, name);
  log_line("running on " + x_.vendor() + " (" + name + ")");
}

void Wm::reload() {
  ConfigResult result = load_config(config_path_);
  for (const std::string &warning : result.warnings) log_line("config: " + warning);
  config_ = std::move(result.config);
  refresh_monitors();
  apply_config();
}

void Wm::apply_config() {
  close_menu();  // it has the old look and keys
  // The choice made in the desktop's settings, for all of its programs.
  Config config = config_;
  apply_theme(config, x_.text(x_.root(), x_.atoms()._NEXO_THEME));
  const int icon_before = style_.icon;
  style_ = make_style(config, detect_scale());
  if (style_.icon != icon_before)
    for (const auto &c : clients_) read_icon(*c);
  for (const std::string &warning : keys_.bind(config_.keys)) log_line("keys: " + warning);
  set_workspace_count(static_cast<std::uint32_t>(config_.workspaces));
  for (const auto &c : clients_) update_corner_lines(*c, false);  // their size may be another one now
  layout_all();
  for (const auto &c : clients_) {
    update_shape(*c);
    xcb_change_window_attributes(x_, c->frame, XCB_CW_BACK_PIXEL, &style_.colors.plane);
    c->needs_redraw = true;
  }
}

double Wm::detect_scale() const {
  constexpr double kPercent = 100.0;
  if (config_.scale_percent != 0) return config_.scale_percent / kPercent;
  const std::string resources = x_.text(x_.root(), XCB_ATOM_RESOURCE_MANAGER);
  constexpr std::string_view kKey = "Xft.dpi:";
  std::size_t at = resources.find(kKey);
  while (at != std::string::npos && at != 0 && resources[at - 1] != '\n')
    at = resources.find(kKey, at + 1);
  if (at == std::string::npos) return 1.0;
  // Whole DPI are enough, and strtol doesn't depend on the locale.
  const long dpi = std::strtol(resources.c_str() + at + kKey.size(), nullptr, 10);
  constexpr long kMinDpi = 48, kMaxDpi = 384;
  if (dpi < kMinDpi || dpi > kMaxDpi) return 1.0;
  return static_cast<double>(dpi) / kBaseDpi;
}

void Wm::manage_existing() {
  const Reply<xcb_query_tree_reply_t> tree(
      xcb_query_tree_reply(x_, xcb_query_tree(x_, x_.root()), nullptr));
  if (!tree) return;
  const xcb_window_t *children = xcb_query_tree_children(tree.get());
  for (int i = 0; i < xcb_query_tree_children_length(tree.get()); ++i) manage(children[i], true);
}

void Wm::manage(xcb_window_t w, bool existing) {
  if (find(w)) return;
  const auto attributes_cookie = xcb_get_window_attributes(x_, w);
  const auto geometry_cookie = xcb_get_geometry(x_, w);
  const Reply<xcb_get_window_attributes_reply_t> attributes(
      xcb_get_window_attributes_reply(x_, attributes_cookie, nullptr));
  const Reply<xcb_get_geometry_reply_t> geometry(
      xcb_get_geometry_reply(x_, geometry_cookie, nullptr));
  if (!attributes || !geometry || attributes->override_redirect ||
      attributes->_class == XCB_WINDOW_CLASS_INPUT_ONLY)
    return;
  if (existing && attributes->map_state == XCB_MAP_STATE_UNMAPPED) {
    const auto state = x_.cardinals(w, x_.atoms().WM_STATE, x_.atoms().WM_STATE, 2);
    if (state.empty() || state[0] != kIconicState) return;
  }

  // Select events before reading, so no later change can be missed.
  xcb_change_window_attributes(x_, w, XCB_CW_EVENT_MASK, &kClientEvents);
  bool shaped = false;
  if (has_shape_) {
    xcb_shape_select_input(x_, w, 1);
    const Reply<xcb_shape_query_extents_reply_t> shape(
        xcb_shape_query_extents_reply(x_, xcb_shape_query_extents(x_, w), nullptr));
    shaped = shape && shape->bounding_shaped;
  }

  clients_.push_back(std::make_unique<Client>());
  Client &c = *clients_.back();
  c.shaped = shaped;
  c.window = w;
  c.original_border = geometry->border_width;
  c.workspace = workspace_;
  read_title(c);
  read_icon(c);
  read_protocols(c);
  read_size_hints(c);
  read_transient(c);
  read_type(c);
  read_motif_hints(c);
  read_csd(c);
  read_look(c);
  read_strut(c);
  read_initial_state(c);
  read_wm_hints(c);
  c.sandbox = x_.sandbox_of(w);
  if (!c.sandbox.empty()) x_.set_utf8(w, x_.atoms()._NEXOWM_SANDBOX, c.sandbox);

  initial_position(c, {geometry->x, geometry->y, geometry->width, geometry->height}, existing);
  create_frame(c, *attributes);
  pass_opacity(c);
  by_window_[w] = &c;
  stack_.push_back(&c);
  layout(c);
  write_state(c);
  write_workspace(c);

  update_visibility(c);
  if (!c.mapped) write_wm_state(c, kIconicState);
  raise(c);
  lists_dirty_ = true;
  if (c.strut) workareas_dirty_ = true;

  // A new window gets the focus unless its program says it isn't an answer to
  // the user, or the user has done something else since.
  if (existing || !c.mapped || c.is_furniture() || c.type == WindowType::Notification ||
      c.type == WindowType::Splash) {
    recent_.push_back(&c);
    return;
  }
  const auto opened = user_time(c);
  const auto busy = active_ ? user_time(*active_) : std::nullopt;
  const bool related = active_ && c.transient_for == active_->window;
  const bool stale = opened && (*opened == 0 ||
                                (busy && static_cast<std::int32_t>(*opened - *busy) < 0));
  if (active_ && stale && !related) {
    recent_.push_back(&c);
    c.urgent = true;
    write_state(c);
    return;
  }
  recent_.insert(recent_.begin(), &c);
  focus(&c);
}

void Wm::initial_position(Client &c, const Rect &requested, bool existing) {
  const Extents e = extents_for(c);
  const Size size = constrain({requested.w, requested.h}, c.limits);
  Rect r{requested.x, requested.y, size.w, size.h};

  const auto hints =
      x_.cardinals(c.window, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 18);
  constexpr std::uint32_t kUserPosition = 1, kProgramPosition = 4;
  const std::uint32_t flags = hints.empty() ? 0 : hints[0];
  // Many programs claim a position of 0,0 without meaning it.
  const bool positioned = (flags & kUserPosition) ||
                          ((flags & kProgramPosition) && (requested.x != 0 || requested.y != 0));

  if (existing || positioned || c.is_furniture() || c.type == WindowType::Splash ||
      c.type == WindowType::Notification) {
    c.floating = apply_gravity(r, c.gravity, e, 1);
    if (c.is_furniture()) return;
    // Keep the title bar where the pointer can reach it.
    const Rect frame = grow(c.floating, e);
    const Rect &wa = workareas_[monitor_for(frame, monitors_)];
    const Rect title{frame.x, frame.y, frame.w, std::max(1, e.top)};
    if (overlap_area(title, wa) == 0) c.floating = shrink(fit_inside(frame, wa), e);
    // Programs that place a dialog at the pointer don't know of the title bar above it.
    else if (e.top > 0 && title.y < wa.y) c.floating.y += wa.y - title.y;
    return;
  }

  const Rect outer = grow(r, e);
  const Client *parent = find(c.transient_for);
  if (parent) {
    const Rect &p = parent->frame_rect;
    const Rect centred{p.x + (p.w - outer.w) / 2, p.y + (p.h - outer.h) / 2, outer.w, outer.h};
    c.floating = shrink(fit_inside(centred, workareas_[monitor_of(*parent)]), e);
  } else {
    // New windows open where the pointer is.
    std::size_t monitor = 0;
    if (const Reply<xcb_query_pointer_reply_t> pointer(
            xcb_query_pointer_reply(x_, xcb_query_pointer(x_, x_.root()), nullptr));
        pointer)
      monitor = monitor_for({pointer->root_x, pointer->root_y, 1, 1}, monitors_);
    std::vector<Rect> others;
    for (const auto &other : clients_)
      if (other.get() != &c && other->mapped && !other->is_furniture() &&
          other->type != WindowType::Notification)  // those are gone soon
        others.push_back(other->frame_rect);
    const Rect &wa = workareas_[monitor];
    c.floating = shrink(place({outer.w, outer.h}, wa, others), e);
  }
  const Size fitted = constrain({c.floating.w, c.floating.h}, c.limits);
  c.floating.w = fitted.w;
  c.floating.h = fitted.h;
}

void Wm::create_frame(Client &c, const xcb_get_window_attributes_reply_t &attributes) {
  // A window with an alpha channel needs a frame with one, or a compositor
  // could not show what is behind it.
  std::uint8_t depth = x_.screen()->root_depth;
  xcb_visualid_t visual = x_.screen()->root_visual;
  xcb_colormap_t colormap = x_.screen()->default_colormap;
  const Reply<xcb_get_geometry_reply_t> geometry(
      xcb_get_geometry_reply(x_, xcb_get_geometry(x_, c.window), nullptr));
  const bool argb = geometry && geometry->depth == kArgbDepth && depth != kArgbDepth;
  if (argb) {
    depth = kArgbDepth;
    visual = attributes.visual;
    colormap = xcb_generate_id(x_);
    xcb_create_colormap(x_, XCB_COLORMAP_ALLOC_NONE, colormap, x_.root(), visual);
  }
  c.visual = visual;

  c.handle = xcb_generate_id(x_);
  const std::uint32_t handle_values[] = {1, kHandleEvents};
  xcb_create_window(x_, 0, c.handle, x_.root(), 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK,
                    handle_values);

  c.frame = xcb_generate_id(x_);
  // The background shows where the client hasn't drawn yet. Keeping the
  // contents in place on a resize avoids flicker.
  const std::uint32_t frame_values[] = {style_.colors.plane, 0, XCB_GRAVITY_NORTH_WEST, 1,
                                        kFrameEvents, colormap};
  xcb_create_window(x_, depth, c.frame, x_.root(), 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                    visual,
                    XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_BIT_GRAVITY |
                        XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP,
                    frame_values);
  if (argb) xcb_free_colormap(x_, colormap);  // the frame keeps it alive
  by_window_[c.frame] = &c;
  by_window_[c.handle] = &c;

  // If we die, the server gives the window back to the root window.
  xcb_change_save_set(x_, XCB_SET_MODE_INSERT, c.window);
  const std::uint32_t no_border = 0;
  xcb_configure_window(x_, c.window, XCB_CONFIG_WINDOW_BORDER_WIDTH, &no_border);
  // Reparenting a mapped window unmaps it for a moment; not listening
  // meanwhile keeps that apart from the program hiding its window.
  hide_window(c);
  xcb_reparent_window(x_, c.window, c.frame, 0, 0);
  xcb_grab_button(x_, 0, c.window, kDragEvents, XCB_GRAB_MODE_SYNC,
                  XCB_GRAB_MODE_ASYNC, XCB_WINDOW_NONE, XCB_CURSOR_NONE, XCB_BUTTON_INDEX_ANY,
                  XCB_MOD_MASK_ANY);
}

void Wm::unmanage(Client &c, bool gone, bool withdrawn) {
  const Atoms &a = x_.atoms();
  if (menu_ && menu_->client == &c) close_menu();
  if (drag_ && drag_->client == &c) {
    drag_->client = nullptr;
    end_drag();
  }
  if (switch_) {
    std::erase(switch_->clients, &c);
    if (switch_->clients.empty()) {
      end_switch(false);
    } else {
      switch_->selected = std::min(switch_->selected, switch_->clients.size() - 1);
      show_switcher();
    }
  }

  if (!gone) {
    const std::uint32_t no_events = XCB_EVENT_MASK_NO_EVENT;
    xcb_change_window_attributes(x_, c.window, XCB_CW_EVENT_MASK, &no_events);
    xcb_change_window_attributes(x_, c.frame, XCB_CW_EVENT_MASK, &no_events);
    xcb_ungrab_button(x_, XCB_BUTTON_INDEX_ANY, c.window, XCB_MOD_MASK_ANY);
    const Rect back = clamp_to_protocol(
        apply_gravity(c.floating, c.gravity, extents_for(c), -1));
    xcb_reparent_window(x_, c.window, x_.root(), static_cast<std::int16_t>(back.x),
                        static_cast<std::int16_t>(back.y));
    const std::uint32_t values[] = {static_cast<std::uint32_t>(back.w),
                                    static_cast<std::uint32_t>(back.h), c.original_border};
    xcb_configure_window(x_, c.window,
                         XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT |
                             XCB_CONFIG_WINDOW_BORDER_WIDTH,
                         values);
    if (withdrawn) {
      xcb_unmap_window(x_, c.window);
      write_wm_state(c, kWithdrawnState);
      xcb_delete_property(x_, c.window, a._NET_WM_STATE);
      xcb_delete_property(x_, c.window, a._NET_WM_DESKTOP);
    } else {
      xcb_map_window(x_, c.window);
    }
    xcb_change_save_set(x_, XCB_SET_MODE_DELETE, c.window);
  }
  xcb_destroy_window(x_, c.frame);
  xcb_destroy_window(x_, c.handle);

  const bool was_active = active_ == &c;
  if (was_active) active_ = nullptr;
  drop_sync_counter(c);
  by_window_.erase(c.window);
  by_window_.erase(c.frame);
  by_window_.erase(c.handle);
  std::erase(stack_, &c);
  std::erase(recent_, &c);
  std::erase(shaken_off_, &c);
  if (c.strut) workareas_dirty_ = true;
  lists_dirty_ = stack_dirty_ = true;
  const xcb_window_t parent = c.transient_for;
  std::erase_if(clients_, [&](const auto &p) { return p.get() == &c; });

  if (was_active && (gone || withdrawn)) {
    Client *next = find(parent);
    if (next && should_show(*next)) focus(next);
    else focus_best();
  }
}

bool Wm::spawn(const std::string &command) {
  std::vector<std::string> args = split_command(command);
  if (args.empty()) return false;
  std::vector<char *> argv;
  for (std::string &arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);

  posix_spawnattr_t attributes;
  if (posix_spawnattr_init(&attributes) != 0) return false;
  // A process group of its own: signals meant for us don't reach it.
  posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&attributes, 0);
  pid_t pid = 0;
  const int error = posix_spawnp(&pid, argv[0], nullptr, &attributes, argv.data(), environ);
  posix_spawnattr_destroy(&attributes);
  if (error != 0) log_line("cannot run \"" + command + "\": " + std::strerror(error));
  return error == 0;
}

bool Wm::run(int signal_fd) {
  nde::SignOfLife alive;  // for nexo-session
  while (running_) {
    while (running_) {
      alive.give();  // here, too: a flood of events is no reason to be taken for stuck
      const Event event = next_event();
      if (!event) break;
      dispatch(*event);
    }
    settle();
    xcb_flush(x_);
    if (xcb_connection_has_error(x_)) return false;
    // settle() may have read events while waiting for replies.
    if (xcb_generic_event_t *queued = xcb_poll_for_queued_event(x_)) pending_.emplace_back(queued);
    if (!running_ || !pending_.empty()) continue;

    pollfd fds[] = {{xcb_get_file_descriptor(x_), POLLIN, 0}, {signal_fd, POLLIN, 0}};
    alive.give();
    if (poll(fds, 2, alive.wait_at_most(time_to_wait())) < 0 && errno != EINTR) {
      log_line(std::string("poll: ") + std::strerror(errno));
      return false;
    }
    lose_patience();
    char signals[16];
    if (fds[1].revents & POLLIN) {
      const ssize_t count = read(signal_fd, signals, sizeof(signals));
      for (ssize_t i = 0; i < count; ++i) {
        if (signals[i] == 'q') running_ = false;
        else if (signals[i] == 'r') reload();
        else if (signals[i] == 'c')
          while (waitpid(-1, nullptr, WNOHANG) > 0) {}
      }
    }
  }
  return true;
}

Client *Wm::find(xcb_window_t w) const {
  const auto it = by_window_.find(w);
  return it == by_window_.end() ? nullptr : it->second;
}

Rect Wm::screen_rect() const { return {0, 0, screen_size_.w, screen_size_.h}; }

xcb_timestamp_t Wm::server_time() {
  // Changing a property makes the server send an event with its clock.
  const xcb_atom_t property = x_.atoms()._NEXOWM_TIMESTAMP;
  x_.set_cardinals(support_, property, XCB_ATOM_CARDINAL, {0});
  xcb_flush(x_);
  while (true) {
    Event event(xcb_wait_for_event(x_));
    if (!event) return XCB_CURRENT_TIME;  // the connection is gone
    if ((event->response_type & 0x7F) == XCB_PROPERTY_NOTIFY) {
      const auto &e = reinterpret_cast<const xcb_property_notify_event_t &>(*event);
      if (e.window == support_ && e.atom == property) return e.time;
    }
    pending_.push_back(std::move(event));
  }
}

}  // namespace nexowm
