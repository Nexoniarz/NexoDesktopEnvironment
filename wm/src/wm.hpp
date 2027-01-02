// SPDX-License-Identifier: Apache-2.0
// Copyright 2026-2027 Nexoniarz
//
// The window manager. Events change the state here; what follows from the
// state (redraws, stacking, lists on the root window) is brought up to date
// once per batch of events, in settle().
#pragma once

#include <cairo.h>
#include <xcb/xcb_cursor.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "client.hpp"
#include "config.hpp"
#include "decoration.hpp"
#include "keys.hpp"
#include "shake.hpp"
#include "x11.hpp"

namespace nexowm {

// What we listen for on frames; SubstructureRedirect makes the client inside ask
// us before it moves or maps itself.
inline constexpr std::uint32_t kFrameEvents =
    XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
    XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
    XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW | XCB_EVENT_MASK_EXPOSURE;

// The pointer events a drag needs.
inline constexpr std::uint16_t kDragEvents = XCB_EVENT_MASK_BUTTON_PRESS |
                                             XCB_EVENT_MASK_BUTTON_RELEASE |
                                             XCB_EVENT_MASK_POINTER_MOTION;

// Edges of a window being resized, as bits.
enum Edge : unsigned { kNoEdge = 0, kLeft = 1, kRight = 2, kTop = 4, kBottom = 8 };

// The client area for the position a client asked for, by its window gravity
// (sign 1), or the position to give back for a client area (sign -1).
Rect apply_gravity(Rect r, int gravity, const Extents &e, int sign);

class Wm {
 public:
  // Becomes the window manager of the screen; throws std::runtime_error when
  // another one is running and `replace` is false.
  Wm(X11 &x, std::string config_path, bool replace);
  ~Wm();
  Wm(const Wm &) = delete;
  Wm &operator=(const Wm &) = delete;

  // Handles events until quit. Returns false when the X connection was lost.
  bool run(int signal_fd);

 private:
  // --- wm.cpp: start, stop, managing windows ------------------------------
  void acquire_selection(bool replace);
  void redirect_root();
  void announce();
  void manage_existing();
  void manage(xcb_window_t w, bool existing);
  // `gone`: the window no longer exists. `withdrawn`: its owner hid it for
  // good; false when we are leaving and another window manager may take over.
  void unmanage(Client &c, bool gone, bool withdrawn);
  void create_frame(Client &c, const xcb_get_window_attributes_reply_t &attributes);
  void initial_position(Client &c, const Rect &requested, bool existing);
  void reload();
  void apply_config();
  double detect_scale() const;
  bool spawn(const std::string &command);

  // --- properties.cpp: what clients say, and what we tell them --------------
  void read_title(Client &c);
  void read_icon(Client &c);
  void read_protocols(Client &c);
  void read_size_hints(Client &c);
  void read_wm_hints(Client &c);
  void read_transient(Client &c);
  void read_type(Client &c);
  void read_motif_hints(Client &c);
  void read_csd(Client &c);
  void read_look(Client &c);
  void pass_opacity(const Client &c);  // from the window to its frame, where the compositor looks
  void read_strut(Client &c);
  void read_initial_state(Client &c);
  std::optional<std::uint32_t> user_time(const Client &c) const;
  void write_state(const Client &c);
  void write_workspace(const Client &c);
  void write_wm_state(const Client &c, std::uint32_t state);
  void write_extents(const Client &c);
  void write_client_lists();
  void write_workspaces();
  void send_protocol(const Client &c, xcb_atom_t protocol, xcb_timestamp_t time, std::uint32_t third = 0,
                     std::uint32_t fourth = 0);
  Extents extents_for(const Client &c) const;

  // --- layout.cpp: where windows are ----------------------------------------
  void refresh_monitors();
  void refresh_workareas();
  std::size_t monitor_of(const Client &c) const;
  Rect target_client_rect(const Client &c) const;
  void layout(Client &c);
  void layout_all();
  void update_shape(Client &c);
  void update_input_shape(Client &c);
  void update_corner_lines(Client &c, bool wanted);
  void write_look(Client &c);
  void watch_compositor();
  void compositor_changed();
  void restack();
  int layer(const Client &c) const;
  Client *top_parent(Client *c) const;
  void raise(Client &c);
  void lower(Client &c);
  bool should_show(const Client &c) const;
  void update_visibility(Client &c);
  void update_all_visibility();
  void show_window(Client &c);
  void hide_window(Client &c);

  // --- actions.cpp: what the user can do --------------------------------------
  void focus(Client *c);
  void focus_best();
  void activate(Client &c);
  void close(Client &c);
  void set_minimized(Client &c, bool on);
  void set_maximized(Client &c, bool horz, bool vert);
  void set_fullscreen(Client &c, bool on);
  void set_tile(Client &c, Tile tile);
  void move_to_workspace(Client &c, std::uint32_t workspace);
  void switch_workspace(std::uint32_t workspace);
  void set_workspace_count(std::uint32_t count);
  void set_showing_desktop(bool on);
  void run_action(const std::string &action);
  void run_window_action(Client &c, const std::string &action);
  // What the owner of _NEXO_START, the taskbar, is asked to open: the first
  // number of the message. The second is the time.
  static constexpr std::uint32_t kOpenStart = 0, kOpenQuickSettings = 1;
  void tell_taskbar(std::uint32_t what);
  void click();  // its sound, if there is somebody to make it
  xcb_window_t owner_of(xcb_atom_t selection);
  void tell_owner(xcb_window_t owner, xcb_atom_t selection, std::uint32_t what, std::uint32_t time);
  void watch_super();
  void on_raw_input(const xcb_ge_generic_event_t &event);
  void expect_key(xcb_keycode_t code);  // one that may go to an open menu and not to us
  void take_missed_key();
  bool only_a_menu_has_the_keys();

  // --- patience.cpp: programs that hang or draw slowly ----------------------------
  using Clock = std::chrono::steady_clock;
  void ask_for_life(Client &c);
  void on_answer(Client &c);
  void watch_sync();
  void read_sync_counter(Client &c);
  void drop_sync_counter(Client &c);
  void ask_for_drawing(Client &c);
  bool on_sync_event(const xcb_generic_event_t &event);
  int time_to_wait() const;  // for poll(): milliseconds until lose_patience() has something to do, or -1
  void lose_patience();

  // --- drag.cpp: moving and resizing with the pointer --------------------------
  // `pointer_held`: a button press on our own window or grab started this, so
  // the server already sends us everything until the release. Otherwise a
  // program asked, and the pointer has to be taken from it.
  void begin_drag(Client &c, bool resize, unsigned edges, int x, int y, std::uint8_t button,
                  bool pointer_held);
  bool grab_pointer(bool with_button);  // with_button: only if one is held still
  // Without the pointer: the arrow keys, until Enter, Escape or a click.
  void begin_key_drag(Client &c, bool resize);
  void key_in_drag(const xcb_key_press_event_t &e);
  void key_move();
  void key_resize();
  void update_drag();
  void end_drag();
  void drag_move();
  void drag_resize();
  void show_outline(const std::optional<Rect> &area);
  unsigned edges_at(const Client &c, int root_x, int root_y) const;
  void set_cursor(xcb_window_t w, unsigned edges);
  void show_edges(Client &c, xcb_window_t on, unsigned edges);
  void load_cursors();  // of the theme in the X resources; also when that has changed

  // --- menu.cpp: what can be done with a window ---------------------------------------
  std::vector<MenuEntry> menu_entries(const Client &c) const;
  bool grab_keyboard();
  void open_menu(Client &c, int x, int y);
  void open_menu_by_key(Client &c);
  void close_menu();
  void draw_menu_window();
  void select_in_menu(std::optional<std::size_t> entry);
  void step_menu(int step);
  void run_menu();
  void point_in_menu(int x, int y);
  void press_in_menu(const xcb_button_press_event_t &e);
  void release_in_menu(const xcb_button_release_event_t &e);
  void key_in_menu(const xcb_key_press_event_t &e);

  // --- events.cpp ----------------------------------------------------------------
  Event next_event();
  void dispatch(const xcb_generic_event_t &event);
  void settle();
  void on_button_press(const xcb_button_press_event_t &e);
  void on_button_release(const xcb_button_release_event_t &e);
  void on_motion(const xcb_motion_notify_event_t &e);
  void on_key_press(const xcb_key_press_event_t &e);
  void on_key_release(const xcb_key_release_event_t &e);
  void on_map_request(const xcb_map_request_event_t &e);
  void on_unmap(const xcb_unmap_notify_event_t &e);
  void on_configure_request(const xcb_configure_request_event_t &e);
  void on_property(const xcb_property_notify_event_t &e);
  void on_client_message(const xcb_client_message_event_t &e);
  void on_state_message(Client &c, const std::uint32_t *data);
  void on_moveresize_message(Client &c, const std::uint32_t *data);
  void on_focus_in(const xcb_focus_in_event_t &e);
  void on_enter(const xcb_enter_notify_event_t &e);

  // --- overlay.cpp: switcher, notice, frames --------------------------------------
  void draw(Client &c);
  FrameLook look_of(const Client &c) const;
  void begin_switch(const Binding &binding, int step);
  void step_switch(int step);
  void end_switch(bool accept);
  void show_switcher();
  void draw_switcher_window();
  void show_server_notice();
  void draw_notice_window();
  void move_notice();
  Rect notice_rect(Size size) const;
  void close_notice();
  void round_overlay(xcb_window_t w, Size size);
  Style notice_style() const;
  xcb_window_t create_overlay(const Rect &r, std::uint32_t background);
  void paint(xcb_drawable_t target, xcb_visualid_t visual, Size size,
             const std::function<void(cairo_t *)> &draw_contents);

  // --- helpers ------------------------------------------------------------------
  Client *find(xcb_window_t w) const;  // by client window, frame or handle
  xcb_timestamp_t server_time();
  Rect screen_rect() const;

  X11 &x_;
  std::string config_path_;
  Config config_;
  Style style_;
  Keys keys_;

  xcb_window_t support_ = XCB_WINDOW_NONE;  // _NET_SUPPORTING_WM_CHECK; holds the focus if none
  xcb_atom_t selection_ = XCB_ATOM_NONE;    // WM_Sn
  xcb_atom_t lock_ = XCB_ATOM_NONE;  // the selection that nexo-lock has while the screen is locked
  bool has_shape_ = false;
  bool composited_ = false;           // a compositor rounds the corners
  xcb_atom_t compositor_selection_ = XCB_ATOM_NONE;
  std::uint8_t fixes_event_ = 0;      // of XFixes; 0: not there
  std::uint8_t shape_event_ = 0;
  std::uint8_t randr_event_ = 0;
  bool has_randr_ = false;
  std::uint8_t sync_event_ = 0;       // of SYNC; 0: not there

  std::vector<std::unique_ptr<Client>> clients_;  // in the order they came
  std::unordered_map<xcb_window_t, Client *> by_window_;
  std::vector<Client *> stack_;     // bottom to top, before layers are applied
  std::vector<Client *> recent_;    // most recently focused first
  std::vector<xcb_window_t> stacked_;  // what restack() last sent
  Client *active_ = nullptr;
  std::uint32_t focus_sequence_ = 0;  // focus events older than this are stale

  Size screen_size_;
  std::vector<Rect> monitors_;
  std::vector<Rect> workareas_;
  std::uint32_t workspace_ = 0;
  std::uint32_t workspace_count_ = 1;
  bool showing_desktop_ = false;

  struct Drag {
    Client *client = nullptr;
    bool resize = false;
    bool moved = false;
    unsigned edges = kNoEdge;
    std::uint8_t button = 0;
    int start_x = 0, start_y = 0;
    int x = 0, y = 0;
    Rect start_frame;
    DropZone zone;
    bool dirty = false;
    // By keyboard, with what Escape brings back.
    bool keys = false;
    bool max_horz = false, max_vert = false;
    Tile tile = Tile::None;
    Rect floating;
    std::optional<Shake> shake;
    std::optional<Rect> goal;  // of an outline, where the window goes at the end
  };
  std::optional<Drag> drag_;
  void drag_to(Client &c, const Rect &floating);
  void shaken(Client &c);
  std::vector<Client *> shaken_off_;  // minimized by the last shake
  xcb_window_t outline_ = XCB_WINDOW_NONE;

  struct Switch {
    std::uint16_t modifiers = 0;
    std::vector<Client *> clients;
    std::size_t selected = 0;
    xcb_window_t window = XCB_WINDOW_NONE;
  };
  std::optional<Switch> switch_;

  struct Menu {
    xcb_window_t window = XCB_WINDOW_NONE;
    Client *client = nullptr;
    Rect rect;
    std::vector<MenuEntry> entries;
    std::optional<std::size_t> selected;
    bool pointed = false;  // the pointer has been over an entry
  };
  std::optional<Menu> menu_;

  struct Notice {
    xcb_window_t window = XCB_WINDOW_NONE;
    Size size;
    std::string title, body;
  };
  std::optional<Notice> notice_;

  // The last press on a title bar, to recognize a double click.
  xcb_window_t last_click_window_ = XCB_WINDOW_NONE;
  xcb_timestamp_t last_click_time_ = 0;

  xcb_cursor_context_t *cursor_context_ = nullptr;
  std::map<unsigned, xcb_cursor_t> cursors_;

  std::deque<Event> pending_;  // read while waiting for something else
  bool lists_dirty_ = true;
  bool stack_dirty_ = true;
  bool workareas_dirty_ = false;
  bool monitors_dirty_ = false;
  std::uint8_t input_opcode_ = 0;     // of XInput; 0: not there
  xcb_keycode_t expected_key_ = 0;  // pressed, and neither come to us nor given up yet
  xcb_keycode_t released_key_ = 0;    // the last one, and when
  xcb_timestamp_t released_at_ = 0;
  std::uint32_t super_down_ = 0;      // its key code, while nothing else was pressed
  bool running_ = true;
};

}  // namespace nexowm
